// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/voice_stage_workspace_widget.h"

#include "src/core/guild/channel_chat_controller.h"
#include "src/core/guild/channel_voice_session_controller.h"
#include "src/core/guild/guild_catalog_controller.h"
#include "src/net/session_manager.h"
#include "src/platform/uia_window_cleanup.h"
#include "src/ui/channel/channel_context_menus.h"
#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QSignalBlocker>
#include <QtGui/QFontMetrics>
#include <QtGui/QKeyEvent>
#include <QtGui/QLinearGradient>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtGui/QResizeEvent>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {

// ---------------------------------------------------------------------------
// VoiceStageTileModel
// ---------------------------------------------------------------------------

VoiceStageTileModel::VoiceStageTileModel(QObject *parent)
    : QAbstractListModel(parent) {}

int VoiceStageTileModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(_members.size());
}

QVariant VoiceStageTileModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_members.size())) {
        return {};
    }
    const auto &m = _members[static_cast<size_t>(index.row())];
    switch (role) {
    case Qt::DisplayRole:
    case Qt::AccessibleTextRole:
    case StageMemberDisplayNameRole:
        return m.displayName;
    case StageMemberUserIdRole:
        return m.userId;
    case StageMemberRoleBadgeRole:
        return m.roleBadge;
    case StageMemberIsSelfRole:
        return m.isSelf;
    case StageMemberSpeakingRole:
        return m.speaking;
    case StageMemberSelfMutedRole:
        return m.selfMuted;
    case StageMemberSelfDeafenedRole:
        return m.selfDeafened;
    case StageMemberServerMutedRole:
        return m.serverMuted;
    case StageMemberLocallyMutedRole:
        return m.locallyMuted;
    case StageMemberScreenSharingRole:
        return m.screenSharing;
    case StageMemberShareTitleRole:
        return m.shareTitle;
    case StageMemberCameraOnRole:
        return m.cameraOn;
    case StageMemberIsFocusedStreamRole:
        return !_focusedUserId.isEmpty() && m.userId == _focusedUserId;
    default:
        return {};
    }
}

void VoiceStageTileModel::setMembers(
        std::vector<VoiceStageMemberEntry> members,
        const QString &focusedUserId) {
    _focusedUserId = focusedUserId;
    if (members == _members) {
        if (!_members.empty()) {
            emit dataChanged(index(0, 0), index(static_cast<int>(_members.size()) - 1, 0),
                             {StageMemberIsFocusedStreamRole});
        }
        return;
    }
    if (members.size() == _members.size()) {
        _members = std::move(members);
        if (!_members.empty()) {
            emit dataChanged(index(0, 0), index(static_cast<int>(_members.size()) - 1, 0));
        }
        return;
    }
    if (members.size() > _members.size()) {
        const int oldCnt = static_cast<int>(_members.size());
        const int newCnt = static_cast<int>(members.size());
        beginInsertRows(QModelIndex(), oldCnt, newCnt - 1);
        _members = std::move(members);
        endInsertRows();
        if (oldCnt > 0) {
            emit dataChanged(index(0, 0), index(oldCnt - 1, 0));
        }
        return;
    }
    const int oldCnt = static_cast<int>(_members.size());
    const int newCnt = static_cast<int>(members.size());
    beginRemoveRows(QModelIndex(), newCnt, oldCnt - 1);
    _members = std::move(members);
    endRemoveRows();
    if (newCnt > 0) {
        emit dataChanged(index(0, 0), index(newCnt - 1, 0));
    }
}

void VoiceStageTileModel::setFocusedUserId(const QString &focusedUserId) {
    if (_focusedUserId == focusedUserId) {
        return;
    }
    _focusedUserId = focusedUserId;
    if (!_members.empty()) {
        emit dataChanged(index(0, 0), index(static_cast<int>(_members.size()) - 1, 0),
                         {StageMemberIsFocusedStreamRole});
    }
}

// ---------------------------------------------------------------------------
// VoiceStageTileDelegate
// ---------------------------------------------------------------------------

VoiceStageTileDelegate::VoiceStageTileDelegate(bool gridFullSize, QObject *parent)
    : QStyledItemDelegate(parent)
    , _gridFullSize(gridFullSize) {}

QSize VoiceStageTileDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const {
    return _gridFullSize ? QSize(228, 174) : QSize(172, 114);
}

QRect VoiceStageTileDelegate::watchButtonRect(const QRect &cardRect, bool gridFullSize) {
    if (gridFullSize) {
        const int btnW = std::min(126, std::max(84, cardRect.width() - 32));
        const int btnH = 26;
        const int bottomPillTop = cardRect.bottom() - 28;
        return QRect(
            cardRect.center().x() - btnW / 2,
            bottomPillTop - btnH - 6,
            btnW,
            btnH);
    }
    const int btnW = std::min(104, std::max(72, cardRect.width() - 22));
    const int btnH = 22;
    const int bottomPillTop = cardRect.bottom() - 24;
    return QRect(
        cardRect.center().x() - btnW / 2,
        bottomPillTop - btnH - 4,
        btnW,
        btnH);
}

void VoiceStageTileDelegate::paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    if (!painter || !index.isValid()) {
        return;
    }
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    const QRect card = option.rect.adjusted(4, 4, -4, -4);
    const bool speaking = index.data(StageMemberSpeakingRole).toBool();
    const bool focused = index.data(StageMemberIsFocusedStreamRole).toBool();
    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;
    const bool hasFocus = (option.state & QStyle::State_HasFocus) != 0;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    if (speaking) {
        painter->setPen(QPen(pal.success, 2.0));
    } else if (focused) {
        painter->setPen(QPen(pal.lime, 1.6));
    } else {
        painter->setPen(QPen(pal.borderSubtle, 1.0));
    }
    painter->setBrush(hovered ? pal.hoverBg : pal.cardBg);
    painter->drawRoundedRect(QRectF(card), 12.0, 12.0);
    if (hasFocus) {
        Style::Primitives::drawFocusRing(*painter, QRectF(card), 12.0, pal.lime);
    }

    // Top-left role badge & Top-right LIVE / speaking indicator
    const QString roleBadge = index.data(StageMemberRoleBadgeRole).toString().trimmed();
    if (!roleBadge.isEmpty()) {
        const QFont rf = ChannelUi::pixelFont(10, QFont::Bold);
        const QFontMetrics rfm(rf);
        const int rw = rfm.horizontalAdvance(roleBadge) + 12;
        ChannelUi::paintPillBadge(
            *painter,
            card.left() + 8 + rw,
            card.top() + 14,
            roleBadge,
            pal.limeSoft,
            pal.lime,
            16,
            10);
    }

    const bool streaming = index.data(StageMemberScreenSharingRole).toBool();
    const bool cameraOn = index.data(StageMemberCameraOnRole).toBool();
    const bool hasStream = streaming || cameraOn;
    if (streaming) {
        ChannelUi::paintPillBadge(
            *painter,
            card.right() - 8,
            card.top() + 14,
            QCoreApplication::translate("MeetingUI", "LIVE"),
            pal.danger,
            Qt::white,
            16,
            10);
    } else if (speaking) {
        // 3 crisp audio wave bars at top-right
        painter->setPen(Qt::NoPen);
        painter->setBrush(pal.success);
        const int bx = card.right() - 22;
        const int by = card.top() + 8;
        painter->drawRoundedRect(QRectF(bx, by + 4, 3.0, 8.0), 1.5, 1.5);
        painter->drawRoundedRect(QRectF(bx + 5, by, 3.0, 14.0), 1.5, 1.5);
        painter->drawRoundedRect(QRectF(bx + 10, by + 3, 3.0, 10.0), 1.5, 1.5);
    }

    // Center avatar
    const QString userId = index.data(StageMemberUserIdRole).toString();
    const QString name = index.data(StageMemberDisplayNameRole).toString();
    const int avSize = _gridFullSize ? (hasStream ? 48 : 54) : (hasStream ? 30 : 38);
    const qreal avTop = _gridFullSize
        ? (hasStream ? (card.top() + 26.0) : (card.center().y() - avSize / 2.0 - 10.0))
        : (hasStream ? (card.top() + 16.0) : (card.center().y() - avSize / 2.0 - 8.0));
    const QRectF avatarRect(
        card.center().x() - avSize / 2.0,
        avTop,
        avSize,
        avSize);
    if (speaking) {
        painter->setPen(QPen(pal.success, 2.0));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(avatarRect.adjusted(-2.5, -2.5, 2.5, 2.5));
    }
    InitialsAvatarPainter::paintAvatar(
        *painter,
        avatarRect,
        userId.isEmpty() ? name : userId,
        name);

    // Optional share title + interactive "Watch Stream" / "Stop Watching" pill on streaming cards
    if (hasStream) {
        const QRect watchRect = watchButtonRect(card, _gridFullSize);
        if (_gridFullSize) {
            const QString shareTitle = index.data(StageMemberShareTitleRole).toString().trimmed();
            if (!shareTitle.isEmpty()) {
                const QFont sf = ChannelUi::pixelFont(11, QFont::Normal);
                const QFontMetrics sfm(sf);
                const QRect titleRect(card.left() + 12, qRound(avatarRect.bottom()) + 4,
                                      card.width() - 24, std::max(14, watchRect.top() - qRound(avatarRect.bottom()) - 6));
                painter->setFont(sf);
                painter->setPen(pal.textSecondary);
                painter->drawText(titleRect, Qt::AlignCenter,
                                  sfm.elidedText(shareTitle, Qt::ElideRight, titleRect.width()));
            }
        }

        const QString watchText = focused
            ? QCoreApplication::translate("MeetingUI", "Stop Watching")
            : QCoreApplication::translate("MeetingUI", "Watch Stream");
        painter->setPen(focused
            ? QPen(pal.border, 1.0)
            : QPen(Qt::NoPen));
        painter->setBrush(focused
            ? (hovered ? pal.selectedBg : pal.cardAltBg)
            : (hovered ? pal.limeHover : pal.lime));
        painter->drawRoundedRect(QRectF(watchRect), watchRect.height() / 2.0, watchRect.height() / 2.0);

        const QFont wf = ChannelUi::pixelFont(_gridFullSize ? 11 : 10, QFont::Bold);
        painter->setFont(wf);
        painter->setPen(focused ? pal.textPrimary : pal.limeInk);
        const int iconSz = _gridFullSize ? 12 : 11;
        const QFontMetrics wfm(wf);
        const int labelW = wfm.horizontalAdvance(watchText);
        const int totalW = iconSz + 5 + labelW;
        const int startX = watchRect.center().x() - totalW / 2;
        const QPixmap &streamIcon = _icons.pixmap(
            ChannelUi::Glyph::ScreenShare, iconSz, focused ? pal.textSecondary : pal.limeInk, dpr);
        painter->drawPixmap(startX, watchRect.center().y() - iconSz / 2, streamIcon);
        painter->drawText(
            QRect(startX + iconSz + 5, watchRect.top(), labelW + 2, watchRect.height()),
            Qt::AlignVCenter | Qt::AlignLeft,
            watchText);
    }

    // Bottom name pill + side-by-side dual [MicMuted][Deafened] icons!
    const bool selfMuted = index.data(StageMemberSelfMutedRole).toBool();
    const bool selfDeafened = index.data(StageMemberSelfDeafenedRole).toBool();
    const bool serverMuted = index.data(StageMemberServerMutedRole).toBool();
    const bool effectiveMuted = selfMuted || serverMuted || selfDeafened;

    const int pillH = _gridFullSize ? 22 : 18;
    const QRect bottomPill(card.left() + 8, card.bottom() - pillH - 6, card.width() - 16, pillH);
    painter->setPen(QPen(pal.borderSubtle, 1.0));
    painter->setBrush(Style::withOpacity(pal.cardAltBg, pal.dark ? 0.88 : 0.94));
    painter->drawRoundedRect(QRectF(bottomPill), 6.0, 6.0);

    int rightEdge = bottomPill.right() - 6;
    const int audioW = ChannelUi::paintDualAudioStatusIcons(
        *painter,
        _icons,
        rightEdge,
        bottomPill.center().y(),
        12,
        effectiveMuted,
        selfDeafened,
        pal.danger,
        dpr);
    if (audioW > 0) {
        rightEdge -= (audioW + 4);
    }

    painter->setFont(ChannelUi::pixelFont(11, QFont::Medium));
    painter->setPen(pal.textPrimary);
    const int textLeft = bottomPill.left() + 6;
    const int nameW = std::max(0, rightEdge - textLeft);
    const QFontMetrics fm(painter->font());
    painter->drawText(
        QRect(textLeft, bottomPill.top(), nameW, bottomPill.height()),
        Qt::AlignVCenter | Qt::AlignLeft,
        fm.elidedText(name, Qt::ElideRight, nameW));

    painter->restore();
}

bool VoiceStageTileDelegate::editorEvent(
        QEvent *event,
        QAbstractItemModel *,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) {
    if (!event || !index.isValid()) {
        return false;
    }
    const bool hasStream = index.data(StageMemberScreenSharingRole).toBool() ||
        index.data(StageMemberCameraOnRole).toBool();
    if (hasStream && (event->type() == QEvent::MouseButtonPress ||
                      event->type() == QEvent::MouseButtonRelease)) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton) {
            const QRect card = option.rect.adjusted(4, 4, -4, -4);
            if (watchButtonRect(card, _gridFullSize).contains(me->pos())) {
                if (event->type() == QEvent::MouseButtonRelease) {
                    emit watchStreamToggled(index.data(StageMemberUserIdRole).toString());
                }
                return true;
            }
        }
    }
    if (event->type() == QEvent::MouseButtonDblClick) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton) {
            const QString uid = index.data(StageMemberUserIdRole).toString();
            emit tileDoubleClicked(uid);
            if (hasStream) {
                emit watchStreamToggled(uid);
            }
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// VoiceStageDrawerDelegate (Compact horizontal chip in bottom "All Members" drawer)
// ---------------------------------------------------------------------------

VoiceStageDrawerDelegate::VoiceStageDrawerDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {}

QSize VoiceStageDrawerDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &index) const {
    const QFont f = ChannelUi::pixelFont(12, QFont::Medium);
    const QFontMetrics fm(f);
    const int nameW = std::min(120, fm.horizontalAdvance(index.data(StageMemberDisplayNameRole).toString()));
    const bool muted = index.data(StageMemberSelfMutedRole).toBool() ||
        index.data(StageMemberServerMutedRole).toBool() ||
        index.data(StageMemberSelfDeafenedRole).toBool();
    const bool deaf = index.data(StageMemberSelfDeafenedRole).toBool();
    const int extraW = (muted ? 15 : 0) + (deaf ? 15 : 0);
    return QSize(46 + nameW + extraW, 34);
}

void VoiceStageDrawerDelegate::paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    if (!painter || !index.isValid()) {
        return;
    }
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    const QRect chip = option.rect.adjusted(3, 2, -3, -2);
    const bool speaking = index.data(StageMemberSpeakingRole).toBool();
    const bool hasFocus = (option.state & QStyle::State_HasFocus) != 0;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    painter->setPen(QPen(speaking ? pal.success : pal.border, 1.1));
    painter->setBrush(pal.cardBg);
    painter->drawRoundedRect(QRectF(chip), 15.0, 15.0);
    if (hasFocus) {
        Style::Primitives::drawFocusRing(*painter, QRectF(chip), 15.0, pal.lime);
    }

    const QString userId = index.data(StageMemberUserIdRole).toString();
    const QString name = index.data(StageMemberDisplayNameRole).toString();
    const QRectF avRect(chip.left() + 5.0, chip.center().y() - 11.0, 22.0, 22.0);
    InitialsAvatarPainter::paintAvatar(*painter, avRect, userId.isEmpty() ? name : userId, name);

    int rightEdge = chip.right() - 8;
    const bool muted = index.data(StageMemberSelfMutedRole).toBool() ||
        index.data(StageMemberServerMutedRole).toBool() ||
        index.data(StageMemberSelfDeafenedRole).toBool();
    const bool deaf = index.data(StageMemberSelfDeafenedRole).toBool();
    const int audioW = ChannelUi::paintDualAudioStatusIcons(
        *painter, _icons, rightEdge, chip.center().y(), 12, muted, deaf, pal.danger, dpr);
    if (audioW > 0) {
        rightEdge -= (audioW + 4);
    }

    painter->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    painter->setPen(pal.textPrimary);
    const int textLeft = qRound(avRect.right() + 6.0);
    const int availW = std::max(0, rightEdge - textLeft);
    const QFontMetrics fm(painter->font());
    painter->drawText(
        QRect(textLeft, chip.top(), availW, chip.height()),
        Qt::AlignVCenter | Qt::AlignLeft,
        fm.elidedText(name, Qt::ElideRight, availW));

    painter->restore();
}

bool VoiceStageDrawerDelegate::editorEvent(
        QEvent *event,
        QAbstractItemModel *,
        const QStyleOptionViewItem &,
        const QModelIndex &index) {
    if (!event || !index.isValid()) {
        return false;
    }
    if (event->type() == QEvent::MouseButtonRelease) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton) {
            emit memberContextMenuRequested(
                index.data(StageMemberUserIdRole).toString(),
                index.data(StageMemberDisplayNameRole).toString(),
                ChannelUi::mouseGlobalPos(me));
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// PureVoiceDualHeroWidget (Zero GPU VideoCanvas! Real child QPushButtons for Tab/UIA)
// ---------------------------------------------------------------------------

PureVoiceDualHeroWidget::PureVoiceDualHeroWidget(QWidget *parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("channelPureVoiceDualHeroWidget"));

    _inviteBtn = new QPushButton(this);
    _inviteBtn->setObjectName(QStringLiteral("channelHeroInviteFriendsBtn"));
    _inviteBtn->setCursor(Qt::PointingHandCursor);
    _inviteBtn->setFocusPolicy(Qt::StrongFocus);
    _inviteBtn->setIconSize(QSize(13, 13));
    connect(_inviteBtn, &QPushButton::clicked,
            this, &PureVoiceDualHeroWidget::inviteFriendsClicked);

    _shareBtn = new QPushButton(this);
    _shareBtn->setObjectName(QStringLiteral("channelHeroScreenShareBtn"));
    _shareBtn->setCursor(Qt::PointingHandCursor);
    _shareBtn->setFocusPolicy(Qt::StrongFocus);
    _shareBtn->setIconSize(QSize(13, 13));
    connect(_shareBtn, &QPushButton::clicked,
            this, &PureVoiceDualHeroWidget::startScreenShareClicked);

    retranslateUi();
    refreshTheme();
    layoutActionButtons();
}

void PureVoiceDualHeroWidget::setMembers(const std::vector<VoiceStageMemberEntry> &members) {
    if (_members == members) {
        return;
    }
    _members = members;
    update();
}

void PureVoiceDualHeroWidget::refreshTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = devicePixelRatioF();
    const QString btnQss = QStringLiteral(
        "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 9px; padding: 0 8px; outline: none; }"
        "QPushButton:hover { background: %4; border-color: %5; }"
        "QPushButton:pressed { background: %6; border-color: %5; }")
        .arg(ChannelUi::qss(pal.cardBg),
             pal.textPrimary.name(),
             ChannelUi::qss(pal.border),
             ChannelUi::qss(pal.hoverBg),
             pal.lime.name(),
             ChannelUi::qss(pal.selectedBg));
    if (_inviteBtn) {
        _inviteBtn->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
        _inviteBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::UserPlus, 13, pal.lime, dpr)));
        _inviteBtn->setStyleSheet(btnQss);
    }
    if (_shareBtn) {
        _shareBtn->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
        _shareBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::ScreenShare, 13, pal.lime, dpr)));
        _shareBtn->setStyleSheet(btnQss);
    }
    update();
}

void PureVoiceDualHeroWidget::retranslateUi() {
    setAccessibleName(QCoreApplication::translate("MeetingUI", "Pure Voice Stage Dual Hero Cards"));
    if (_inviteBtn) {
        const QString text = QCoreApplication::translate("MeetingUI", "Invite Friends");
        _inviteBtn->setText(text);
        _inviteBtn->setAccessibleName(text);
    }
    if (_shareBtn) {
        const QString text = QCoreApplication::translate("MeetingUI", "Screen Share");
        _shareBtn->setText(text);
        _shareBtn->setAccessibleName(text);
    }
}

void PureVoiceDualHeroWidget::layoutActionButtons() {
    const auto cl = computeCards();
    if (_inviteBtn) {
        _inviteBtn->setGeometry(cl.invitePillBtn);
    }
    if (_shareBtn) {
        _shareBtn->setGeometry(cl.sharePillBtn);
    }
}

void PureVoiceDualHeroWidget::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    layoutActionButtons();
}

PureVoiceDualHeroWidget::CardLayout PureVoiceDualHeroWidget::computeCards() const {
    CardLayout cl;
    const int cardW = std::clamp((width() - 56) / 2, 220, 310);
    const int cardH = std::clamp(height() - 80, 196, 236);
    const int gap = 18;
    const int totalW = cardW * 2 + gap;
    const int startX = std::max(16, (width() - totalW) / 2);
    const int startY = std::max(16, (height() - cardH) / 2 - 14);

    cl.leftHeroCard = QRect(startX, startY, cardW, cardH);
    cl.rightActionCard = QRect(startX + cardW + gap, startY, cardW, cardH);

    const int btnW = (cardW - 34) / 2;
    const int btnY = cl.rightActionCard.bottom() - 46;
    cl.invitePillBtn = QRect(cl.rightActionCard.left() + 14, btnY, btnW, 32);
    cl.sharePillBtn = QRect(cl.invitePillBtn.right() + 7, btnY, btnW, 32);
    return cl;
}

void PureVoiceDualHeroWidget::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = devicePixelRatioF();
    const auto cl = computeCards();

    // -----------------------------------------------------------------------
    // Left Card: Voice Channel Member Avatar Stack Hero Card
    // -----------------------------------------------------------------------
    VoiceStageMemberEntry hero;
    if (!_members.empty()) {
        // Prefer currently speaking member as hero, otherwise first member
        auto spkIt = std::find_if(_members.begin(), _members.end(),
                                  [](const auto &m) { return m.speaking; });
        hero = (spkIt != _members.end()) ? *spkIt : _members.front();
    } else {
        hero.userId = OpenMeeting::SessionManager::instance().userId();
        hero.displayName = OpenMeeting::SessionManager::instance().nickname();
        if (hero.displayName.isEmpty()) {
            hero.displayName = QCoreApplication::translate("MeetingUI", "Waiting for Members");
        }
    }

    p.setPen(hero.speaking ? QPen(pal.success, 2.0) : QPen(pal.border, 1.0));
    p.setBrush(pal.cardBg);
    p.drawRoundedRect(QRectF(cl.leftHeroCard), 16.0, 16.0);

    if (hero.speaking) {
        p.setPen(Qt::NoPen);
        p.setBrush(pal.success);
        const int bx = cl.leftHeroCard.right() - 28;
        const int by = cl.leftHeroCard.top() + 14;
        p.drawRoundedRect(QRectF(bx, by + 5, 3.5, 9.0), 1.5, 1.5);
        p.drawRoundedRect(QRectF(bx + 6, by, 3.5, 16.0), 1.5, 1.5);
        p.drawRoundedRect(QRectF(bx + 12, by + 3, 3.5, 12.0), 1.5, 1.5);
    }

    // Secondary stacked avatars behind/beside primary avatar when >1 members in channel
    const QRectF mainAv(
        cl.leftHeroCard.center().x() - 37.0,
        cl.leftHeroCard.center().y() - 48.0,
        74.0,
        74.0);
    if (_members.size() > 1) {
        int drawnExtra = 0;
        for (const auto &m : _members) {
            if (m.userId == hero.userId) continue;
            const qreal offsetX = (drawnExtra == 0) ? -54.0 : ((drawnExtra == 1) ? 54.0 : 82.0);
            const QRectF miniRect(
                cl.leftHeroCard.center().x() + offsetX - 18.0,
                cl.leftHeroCard.center().y() - 26.0,
                36.0,
                36.0);
            if (m.speaking) {
                p.setPen(QPen(pal.success, 1.6));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(miniRect.adjusted(-1.5, -1.5, 1.5, 1.5));
            }
            InitialsAvatarPainter::paintAvatar(p, miniRect, m.userId, m.displayName);
            if (++drawnExtra >= 2) break;
        }
    }

    if (hero.speaking) {
        p.setPen(QPen(pal.success, 2.4));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(mainAv.adjusted(-3.5, -3.5, 3.5, 3.5));
    }
    InitialsAvatarPainter::paintAvatar(p, mainAv, hero.userId, hero.displayName);

    // Bottom pill with side-by-side dual [MicMuted][Deafened] icons + name
    const bool heroMuted = hero.selfMuted || hero.serverMuted || hero.selfDeafened;
    const QFont nf = ChannelUi::pixelFont(12, QFont::DemiBold);
    const QFontMetrics nfm(nf);
    const int iconAreaW = (heroMuted ? 15 : 0) + (hero.selfDeafened ? 15 : 0);
    const int pillW = std::min(cl.leftHeroCard.width() - 24,
                               nfm.horizontalAdvance(hero.displayName) + iconAreaW + 24);
    const QRect namePill(
        cl.leftHeroCard.left() + 14,
        cl.leftHeroCard.bottom() - 40,
        std::max(72, pillW),
        26);
    p.setPen(QPen(pal.borderSubtle, 1.0));
    p.setBrush(pal.cardAltBg);
    p.drawRoundedRect(QRectF(namePill), 8.0, 8.0);

    int rx = namePill.right() - 8;
    const int consumed = ChannelUi::paintDualAudioStatusIcons(
        p, _icons, rx, namePill.center().y(), 13, heroMuted, hero.selfDeafened, pal.danger, dpr);
    if (consumed > 0) {
        rx -= (consumed + 5);
    }

    p.setFont(nf);
    p.setPen(pal.textPrimary);
    const int textW = std::max(0, rx - (namePill.left() + 9));
    p.drawText(
        QRect(namePill.left() + 9, namePill.top(), textW, namePill.height()),
        Qt::AlignVCenter | Qt::AlignLeft,
        nfm.elidedText(hero.displayName, Qt::ElideRight, textW));

    // -----------------------------------------------------------------------
    // Right Card: Theme-Cohesive Accent-Tinted Quick Action Hero Card
    // -----------------------------------------------------------------------
    QLinearGradient grad(cl.rightActionCard.topLeft(), cl.rightActionCard.bottomRight());
    const double cardAlpha = pal.cardBg.alphaF();
    if (pal.dark) {
        grad.setColorAt(0.0, Style::withOpacity(QColor(0x1D, 0x2F, 0x48), cardAlpha));
        grad.setColorAt(1.0, Style::withOpacity(QColor(0x17, 0x22, 0x34), cardAlpha));
    } else {
        auto blendColor = [](const QColor &base, const QColor &tint, double ratio, int alpha) {
            return QColor(
                qRound(base.red() * (1.0 - ratio) + tint.red() * ratio),
                qRound(base.green() * (1.0 - ratio) + tint.green() * ratio),
                qRound(base.blue() * (1.0 - ratio) + tint.blue() * ratio),
                alpha);
        };
        grad.setColorAt(0.0, pal.cardBg);
        grad.setColorAt(1.0, blendColor(pal.cardBg, pal.lime, 0.14, pal.cardBg.alpha()));
    }

    p.setPen(QPen(Style::withOpacity(pal.lime, pal.dark ? 0.42 : 0.30), 1.0));
    p.setBrush(grad);
    p.drawRoundedRect(QRectF(cl.rightActionCard), 16.0, 16.0);

    // Center accent emblem
    const QRectF emblemCircle(
        cl.rightActionCard.center().x() - 28.0,
        cl.rightActionCard.top() + 34.0,
        56.0,
        56.0);
    p.setPen(QPen(Style::withOpacity(pal.lime, 0.35), 1.0));
    p.setBrush(pal.limeSoft);
    p.drawEllipse(emblemCircle);
    const QPixmap &shareEmblem = _icons.pixmap(ChannelUi::Glyph::ScreenShare, 26, pal.lime, dpr);
    p.drawPixmap(qRound(emblemCircle.center().x() - 13.0), qRound(emblemCircle.center().y() - 13.0), shareEmblem);

    p.setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
    p.setPen(pal.textPrimary);
    p.drawText(
        QRect(cl.rightActionCard.left() + 14, qRound(emblemCircle.bottom() + 8.0),
              cl.rightActionCard.width() - 28, 22),
        Qt::AlignCenter,
        QCoreApplication::translate("MeetingUI", "Invite friends to squad up or share screen in HD"));
}

void PureVoiceDualHeroWidget::mouseReleaseEvent(QMouseEvent *event) {
    if (!event) return;
    const auto cl = computeCards();
    if (event->button() == Qt::RightButton && cl.leftHeroCard.contains(event->pos()) && !_members.empty()) {
        auto spkIt = std::find_if(_members.begin(), _members.end(),
                                  [](const auto &m) { return m.speaking; });
        const auto &hero = (spkIt != _members.end()) ? *spkIt : _members.front();
        emit memberContextMenuRequested(
            hero.userId, hero.displayName, ChannelUi::mouseGlobalPos(event));
    }
}

// ---------------------------------------------------------------------------
// CpuFallbackVideoViewport
// ---------------------------------------------------------------------------

CpuFallbackVideoViewport::CpuFallbackVideoViewport(QWidget *parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("channelStageVideoViewportHost"));
    Style::setSurfaceRole(*this, Style::SurfaceRole::MediaCanvasExcluded);
}

void CpuFallbackVideoViewport::setFrame(const QImage &frame) {
    _frame = frame;
    update();
}

void CpuFallbackVideoViewport::clearFrame() {
    if (!_frame.isNull()) {
        _frame = QImage();
        update();
    }
}

void CpuFallbackVideoViewport::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.fillRect(rect(), QColor(0x0B, 0x0D, 0x12));
    if (!_frame.isNull()) {
        const QSize scaled = _frame.size().scaled(size(), Qt::KeepAspectRatio);
        const QRect dst(
            (width() - scaled.width()) / 2,
            (height() - scaled.height()) / 2,
            scaled.width(),
            scaled.height());
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        p.drawImage(dst, _frame);
    }
}

void CpuFallbackVideoViewport::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    emit viewportResized();
}

// ---------------------------------------------------------------------------
// VoiceStageWorkspaceWidget
// ---------------------------------------------------------------------------

VoiceStageWorkspaceWidget::VoiceStageWorkspaceWidget(
        OpenMeeting::GuildCatalogController *guildCatalog,
        OpenMeeting::ChannelChatController *channelChat,
        OpenMeeting::ChannelVoiceSessionController *voiceSession,
        QWidget *parent)
    : QWidget(parent)
    , _guildCatalog(guildCatalog)
    , _channelChat(channelChat)
    , _voiceSession(voiceSession) {
    setObjectName(QStringLiteral("channelVoiceStageWorkspaceWidget"));

    _renderPullTimer.setInterval(16); // ~60 FPS only while an active video/share stream exists
    connect(&_renderPullTimer, &QTimer::timeout,
            this, &VoiceStageWorkspaceWidget::onVideoRenderTick);

    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // -----------------------------------------------------------------------
    // 1. Center Dark Stage Column
    // -----------------------------------------------------------------------
    _stageCenterCol = new QWidget(this);
    _stageCenterCol->setObjectName(QStringLiteral("channelVoiceStageCenterCol"));
    auto *stageColLay = new QVBoxLayout(_stageCenterCol);
    stageColLay->setContentsMargins(0, 0, 0, 0);
    stageColLay->setSpacing(0);

    // Stage Top Bar (48px)
    auto *topBar = new QWidget(_stageCenterCol);
    topBar->setObjectName(QStringLiteral("channelVoiceStageTopBar"));
    topBar->setFixedHeight(48);
    auto *topRow = new QHBoxLayout(topBar);
    topRow->setContentsMargins(18, 0, 16, 0);
    topRow->setSpacing(8);

    _stageSpeakerIconLabel = new QLabel(topBar);
    _stageSpeakerIconLabel->setFixedSize(16, 16);
    topRow->addWidget(_stageSpeakerIconLabel, 0, Qt::AlignVCenter);

    _stageTitleLabel = new QLabel(topBar);
    _stageTitleLabel->setFont(ChannelUi::pixelFont(14, QFont::Bold));
    topRow->addWidget(_stageTitleLabel, 0, Qt::AlignVCenter);

    topRow->addStretch(1);

    // Layout Mode Capsule Switcher (Free Mode / Share Focus / Grid View)
    auto *modePillWrap = new QWidget(topBar);
    modePillWrap->setObjectName(QStringLiteral("channelStageModeCapsuleWrap"));
    auto *modePillRow = new QHBoxLayout(modePillWrap);
    modePillRow->setContentsMargins(3, 3, 3, 3);
    modePillRow->setSpacing(2);

    auto makeModeBtn = [&](const QString &objName, VoiceStageLayoutMode m) {
        auto *btn = new QPushButton(modePillWrap);
        btn->setObjectName(objName);
        btn->setFixedHeight(24);
        btn->setCursor(Qt::PointingHandCursor);
        connect(btn, &QPushButton::clicked, this, [this, m] {
            setLayoutMode(m);
        });
        modePillRow->addWidget(btn);
        return btn;
    };
    _modeFreeBtn = makeModeBtn(QStringLiteral("channelStageModeFreeBtn"), VoiceStageLayoutMode::FreeMode);
    _modeFocusBtn = makeModeBtn(QStringLiteral("channelStageModeFocusBtn"), VoiceStageLayoutMode::ShareFocus);
    _modeGridBtn = makeModeBtn(QStringLiteral("channelStageModeGridBtn"), VoiceStageLayoutMode::GridView);
    topRow->addWidget(modePillWrap, 0, Qt::AlignVCenter);

    _topShareBtn = new QPushButton(topBar);
    _topShareBtn->setObjectName(QStringLiteral("channelStageTopShareBtn"));
    _topShareBtn->setFixedSize(30, 30);
    _topShareBtn->setCursor(Qt::PointingHandCursor);
    connect(_topShareBtn, &QPushButton::clicked,
            this, &VoiceStageWorkspaceWidget::screenShareActionRequested);
    topRow->addWidget(_topShareBtn, 0, Qt::AlignVCenter);

    _topChatToggleBtn = new QPushButton(topBar);
    _topChatToggleBtn->setObjectName(QStringLiteral("channelStageTopChatToggleBtn"));
    _topChatToggleBtn->setFixedSize(30, 30);
    _topChatToggleBtn->setCursor(Qt::PointingHandCursor);
    connect(_topChatToggleBtn, &QPushButton::clicked, this, [this] {
        _voiceChatVisible = !_voiceChatVisible;
        _voiceChatCol->setVisible(_voiceChatVisible);
        if (_voiceChatVisible) {
            _voiceChatHasUnread = false;
            markVoiceChatReadIfVisible();
        }
        refreshTheme();
        layoutFloatingStageAnchors();
    });
    topRow->addWidget(_topChatToggleBtn, 0, Qt::AlignVCenter);

    stageColLay->addWidget(topBar);

    // Stage Body Host
    _stageBodyHost = new QWidget(_stageCenterCol);
    auto *bodyLay = new QVBoxLayout(_stageBodyHost);
    bodyLay->setContentsMargins(16, 6, 16, 52); // bottom margin reserves space for floating anchors
    bodyLay->setSpacing(10);

    // (a) Pure Voice Dual Hero Widget (shown when no active video/share & mode != Grid)
    _pureVoiceHero = new PureVoiceDualHeroWidget(_stageBodyHost);
    connect(_pureVoiceHero, &PureVoiceDualHeroWidget::inviteFriendsClicked, this, [this] {
        if (!_guildId.isEmpty() && !_voiceChannelId.isEmpty()) {
            emit inviteToVoiceChannelRequested(_guildId, _voiceChannelId, _voiceChannelName);
        }
    });
    connect(_pureVoiceHero, &PureVoiceDualHeroWidget::startScreenShareClicked,
            this, &VoiceStageWorkspaceWidget::screenShareActionRequested);
    connect(_pureVoiceHero, &PureVoiceDualHeroWidget::memberContextMenuRequested,
            this, [this](const QString &uid, const QString &name, const QPoint &pos) {
                emit memberContextMenuRequested(_guildId, uid, name, _voiceChannelId, pos);
            });
    bodyLay->addWidget(_pureVoiceHero, 1);

    // (b) 16:9 Screen Share / Video Section (hidden until an active stream exists; NO VideoCanvas yet!)
    _videoShareSection = new QWidget(_stageBodyHost);
    _videoShareSection->setObjectName(QStringLiteral("channelStageVideoShareSection"));
    auto *videoSecLay = new QVBoxLayout(_videoShareSection);
    videoSecLay->setContentsMargins(0, 0, 0, 0);
    videoSecLay->setSpacing(0);

    _hudOverlayBar = new QWidget(_videoShareSection);
    _hudOverlayBar->setFixedHeight(34);
    auto *hudRow = new QHBoxLayout(_hudOverlayBar);
    hudRow->setContentsMargins(10, 0, 10, 0);
    hudRow->setSpacing(8);

    _hudLiveBadge = new QLabel(QCoreApplication::translate("MeetingUI", "LIVE"), _hudOverlayBar);
    _hudLiveBadge->setFont(ChannelUi::pixelFont(10, QFont::Bold));
    _hudLiveBadge->setContentsMargins(6, 2, 6, 2);
    hudRow->addWidget(_hudLiveBadge, 0, Qt::AlignVCenter);

    _hudStreamTitleLabel = new QLabel(_hudOverlayBar);
    _hudStreamTitleLabel->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    hudRow->addWidget(_hudStreamTitleLabel, 0, Qt::AlignVCenter);

    _hudProcessAudioTag = new QLabel(_hudOverlayBar);
    _hudProcessAudioTag->setFont(ChannelUi::pixelFont(11, QFont::Medium));
    _hudProcessAudioTag->setContentsMargins(6, 1, 6, 1);
    _hudProcessAudioTag->hide();
    hudRow->addWidget(_hudProcessAudioTag, 0, Qt::AlignVCenter);

    hudRow->addStretch(1);

    _hudQualityTag = new QLabel(_hudOverlayBar);
    _hudQualityTag->setFont(ChannelUi::pixelFont(11, QFont::Medium));
    _hudQualityTag->setContentsMargins(7, 2, 7, 2);
    hudRow->addWidget(_hudQualityTag, 0, Qt::AlignVCenter);

    _hudStreamVolumeSlider = new QSlider(Qt::Horizontal, _hudOverlayBar);
    _hudStreamVolumeSlider->setObjectName(QStringLiteral("channelStageStreamVolumeSlider"));
    _hudStreamVolumeSlider->setRange(0, 200);
    _hudStreamVolumeSlider->setValue(100);
    _hudStreamVolumeSlider->setFixedWidth(84);
    connect(_hudStreamVolumeSlider, &QSlider::valueChanged, this, [this](int val) {
        if (_hudStreamVolumeValLabel) {
            _hudStreamVolumeValLabel->setText(QStringLiteral("%1%").arg(val));
        }
        if (_voiceSession && !_hudBoundSharerUserId.isEmpty()) {
            _voiceSession->setParticipantVolumePercent(_hudBoundSharerUserId, val);
        }
    });
    hudRow->addWidget(_hudStreamVolumeSlider, 0, Qt::AlignVCenter);

    _hudStreamVolumeValLabel = new QLabel(QStringLiteral("100%"), _hudOverlayBar);
    _hudStreamVolumeValLabel->setFont(ChannelUi::pixelFont(11, QFont::Medium));
    _hudStreamVolumeValLabel->setFixedWidth(36);
    hudRow->addWidget(_hudStreamVolumeValLabel, 0, Qt::AlignVCenter);

    _hudStopWatchingBtn = new QPushButton(_hudOverlayBar);
    _hudStopWatchingBtn->setObjectName(QStringLiteral("channelStageStopWatchingBtn"));
    _hudStopWatchingBtn->setFixedHeight(24);
    _hudStopWatchingBtn->setCursor(Qt::PointingHandCursor);
    connect(_hudStopWatchingBtn, &QPushButton::clicked,
            this, &VoiceStageWorkspaceWidget::clearWatchedStream);
    hudRow->addWidget(_hudStopWatchingBtn, 0, Qt::AlignVCenter);

    videoSecLay->addWidget(_hudOverlayBar);

    _videoViewportHost = new CpuFallbackVideoViewport(_videoShareSection);
    _videoViewportHost->setMinimumHeight(220);
    connect(_videoViewportHost, &CpuFallbackVideoViewport::viewportResized,
            this, &VoiceStageWorkspaceWidget::syncVideoCanvasGeometryAndTiles);
    videoSecLay->addWidget(_videoViewportHost, 1);

    _videoShareSection->hide();
    bodyLay->addWidget(_videoShareSection, 3);

    // (c) VoiceStageTileListView (100% MVD member card strip below 16:9 share, or full grid in GridView!)
    _tileListView = new QListView(_stageBodyHost);
    _tileListView->setObjectName(QStringLiteral("channelVoiceStageTileListView"));
    _tileListView->setViewMode(QListView::IconMode);
    _tileListView->setFlow(QListView::LeftToRight);
    _tileListView->setWrapping(false);
    _tileListView->setResizeMode(QListView::Adjust);
    _tileListView->setMovement(QListView::Static);
    _tileListView->setFrameShape(QFrame::NoFrame);
    _tileListView->setSelectionMode(QAbstractItemView::NoSelection);
    _tileListView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _tileListView->setMouseTracking(true);
    _tileListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _tileListView->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    _tileListView->setContextMenuPolicy(Qt::CustomContextMenu);
    _tileListView->viewport()->setAutoFillBackground(false);

    _tileModel = new VoiceStageTileModel(this);
    _tileDelegate = new VoiceStageTileDelegate(false, _tileListView);
    _tileListView->setModel(_tileModel);
    _tileListView->setItemDelegate(_tileDelegate);
    _tileListView->installEventFilter(this);

    connect(_tileDelegate, &VoiceStageTileDelegate::watchStreamToggled,
            this, &VoiceStageWorkspaceWidget::toggleWatchMemberStream);
    connect(_tileListView, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const auto [idx, globalPos] = ChannelUi::resolveContextMenuTarget(_tileListView, pos);
        if (!idx.isValid()) return;
        emit memberContextMenuRequested(
            _guildId,
            idx.data(StageMemberUserIdRole).toString(),
            idx.data(StageMemberDisplayNameRole).toString(),
            _voiceChannelId,
            globalPos);
    });

    _tileListView->hide();
    bodyLay->addWidget(_tileListView, 1);

    stageColLay->addWidget(_stageBodyHost, 1);

    // -----------------------------------------------------------------------
    // Bottom Dual Floating Anchors + Expandable All-Members MVD Drawer
    // -----------------------------------------------------------------------
    _backToTextPillBtn = new QPushButton(_stageCenterCol);
    _backToTextPillBtn->setObjectName(QStringLiteral("channelStageBackToTextPillBtn"));
    _backToTextPillBtn->setFixedHeight(32);
    _backToTextPillBtn->setCursor(Qt::PointingHandCursor);
    connect(_backToTextPillBtn, &QPushButton::clicked, this, [this] {
        if (!_guildId.isEmpty() && !_lastTextChannelId.isEmpty()) {
            emit returnToTextChannelRequested(_guildId, _lastTextChannelId);
        }
    });

    _allMembersDrawerBtn = new QPushButton(_stageCenterCol);
    _allMembersDrawerBtn->setObjectName(QStringLiteral("channelStageAllMembersHandleBtn"));
    _allMembersDrawerBtn->setFixedHeight(32);
    _allMembersDrawerBtn->setCursor(Qt::PointingHandCursor);
    connect(_allMembersDrawerBtn, &QPushButton::clicked, this, [this] {
        _allMembersDrawerVisible = !_allMembersDrawerVisible;
        _allMembersDrawerFrame->setVisible(_allMembersDrawerVisible);
        retranslateUi();
        layoutFloatingStageAnchors();
    });

    _allMembersDrawerFrame = new QFrame(_stageCenterCol);
    _allMembersDrawerFrame->setObjectName(QStringLiteral("channelStageAllMembersDrawer"));
    auto *drawerLay = new QVBoxLayout(_allMembersDrawerFrame);
    drawerLay->setContentsMargins(10, 6, 10, 6);
    drawerLay->setSpacing(0);

    _drawerListView = new QListView(_allMembersDrawerFrame);
    _drawerListView->setObjectName(QStringLiteral("channelStageAllMembersDrawerListView"));
    _drawerListView->setViewMode(QListView::IconMode);
    _drawerListView->setFlow(QListView::LeftToRight);
    _drawerListView->setWrapping(true);
    _drawerListView->setResizeMode(QListView::Adjust);
    _drawerListView->setMovement(QListView::Static);
    _drawerListView->setFrameShape(QFrame::NoFrame);
    _drawerListView->setSelectionMode(QAbstractItemView::NoSelection);
    _drawerListView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _drawerListView->setMouseTracking(true);
    _drawerListView->setContextMenuPolicy(Qt::CustomContextMenu);
    _drawerListView->viewport()->setAutoFillBackground(false);

    _drawerDelegate = new VoiceStageDrawerDelegate(_drawerListView);
    _drawerListView->setModel(_tileModel);
    _drawerListView->setItemDelegate(_drawerDelegate);
    _drawerListView->installEventFilter(this);
    connect(_drawerDelegate, &VoiceStageDrawerDelegate::memberContextMenuRequested,
            this, [this](const QString &uid, const QString &name, const QPoint &pos) {
                emit memberContextMenuRequested(_guildId, uid, name, _voiceChannelId, pos);
            });
    connect(_drawerListView, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const auto [idx, globalPos] = ChannelUi::resolveContextMenuTarget(_drawerListView, pos);
        if (!idx.isValid()) return;
        emit memberContextMenuRequested(
            _guildId,
            idx.data(StageMemberUserIdRole).toString(),
            idx.data(StageMemberDisplayNameRole).toString(),
            _voiceChannelId,
            globalPos);
    });

    drawerLay->addWidget(_drawerListView);
    _allMembersDrawerFrame->hide();

    root->addWidget(_stageCenterCol, 1);

    // -----------------------------------------------------------------------
    // 2. Right 316px Collapsible Voice-Channel Collaboration Chat Column
    // -----------------------------------------------------------------------
    _voiceChatCol = new QWidget(this);
    _voiceChatCol->setObjectName(QStringLiteral("channelVoiceStageChatCol"));
    _voiceChatCol->setFixedWidth(kVoiceChatColumnWidth);
    auto *vcLay = new QVBoxLayout(_voiceChatCol);
    vcLay->setContentsMargins(0, 0, 0, 0);
    vcLay->setSpacing(0);

    auto *vcTop = new QWidget(_voiceChatCol);
    vcTop->setFixedHeight(48);
    auto *vcTopRow = new QHBoxLayout(vcTop);
    vcTopRow->setContentsMargins(14, 0, 10, 0);
    vcTopRow->setSpacing(6);

    _voiceChatTitleLabel = new QLabel(vcTop);
    _voiceChatTitleLabel->setFont(ChannelUi::pixelFont(13, QFont::Bold));
    vcTopRow->addWidget(_voiceChatTitleLabel, 1, Qt::AlignVCenter);

    _voiceChatCloseBtn = new QPushButton(vcTop);
    _voiceChatCloseBtn->setObjectName(QStringLiteral("channelVoiceChatCloseBtn"));
    _voiceChatCloseBtn->setFixedSize(26, 26);
    _voiceChatCloseBtn->setCursor(Qt::PointingHandCursor);
    _voiceChatCloseBtn->setFlat(true);
    connect(_voiceChatCloseBtn, &QPushButton::clicked, this, [this] {
        _voiceChatVisible = false;
        _voiceChatCol->hide();
        refreshTheme();
        layoutFloatingStageAnchors();
    });
    vcTopRow->addWidget(_voiceChatCloseBtn, 0, Qt::AlignVCenter);
    vcLay->addWidget(vcTop);

    _voiceChatHintLabel = new QLabel(_voiceChatCol);
    _voiceChatHintLabel->setWordWrap(true);
    _voiceChatHintLabel->setFont(ChannelUi::pixelFont(11, QFont::Normal));
    _voiceChatHintLabel->setContentsMargins(14, 6, 14, 6);
    vcLay->addWidget(_voiceChatHintLabel);

    _voiceChatListView = new QListView(_voiceChatCol);
    _voiceChatListView->setObjectName(QStringLiteral("channelVoiceStageChatListView"));
    _voiceChatListView->setFrameShape(QFrame::NoFrame);
    _voiceChatListView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _voiceChatListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _voiceChatListView->setSelectionMode(QAbstractItemView::NoSelection);
    _voiceChatListView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _voiceChatListView->setMouseTracking(true);
    _voiceChatListView->setUniformItemSizes(false);
    _voiceChatListView->setResizeMode(QListView::Adjust);
    _voiceChatListView->setContextMenuPolicy(Qt::CustomContextMenu);
    _voiceChatListView->viewport()->setAutoFillBackground(false);

    _voiceChatModel = new ChannelMessageListModel(_voiceChatListView);
    _voiceChatDelegate = new ChannelMessageItemDelegate(_voiceChatModel, true, _voiceChatListView);
    _voiceChatListView->setModel(_voiceChatModel);
    _voiceChatListView->setItemDelegate(_voiceChatDelegate);
    _voiceChatListView->installEventFilter(this);
    attachChatMediaAndAnimationDriver(_voiceChatListView, _voiceChatModel, _voiceChatDelegate);

    connect(_voiceChatDelegate, &ChannelMessageItemDelegate::reactionToggleRequested,
            this, [this](const QString &msgId, const QString &emoji) {
                if (_channelChat && !_guildId.isEmpty() && !_voiceChannelId.isEmpty()) {
                    _channelChat->toggleReaction(_guildId, _voiceChannelId, msgId, emoji);
                }
            });
    connect(_voiceChatDelegate, &ChannelMessageItemDelegate::quickEmojiPickerRequested,
            this, [this](const QString &msgId, const QPoint &globalPos) {
                showQuickEmojiPopup(this, globalPos, [this, msgId](const QString &emoji) {
                    if (_channelChat && !_guildId.isEmpty() && !_voiceChannelId.isEmpty()) {
                        _channelChat->toggleReaction(_guildId, _voiceChannelId, msgId, emoji);
                    }
                });
            });
    connect(_voiceChatDelegate, &ChannelMessageItemDelegate::replyRequested,
            this, [this](const QString &msgId, const QString &sender, const QString &prev) {
                if (_voiceChatComposer) {
                    _voiceChatComposer->setReplyContext(msgId, sender, prev);
                }
            });
    connect(_voiceChatDelegate, &ChannelMessageItemDelegate::messageMoreMenuRequested,
            this, [this](const QString &msgId,
                         const QString &content,
                         bool pinned,
                         const QString &senderUserId,
                         const QPoint &globalPos) {
                ChannelContextMenus::popupMessageMoreMenu(
                    this,
                    globalPos,
                    _guildId,
                    _voiceChannelId,
                    msgId,
                    content,
                    pinned,
                    senderUserId,
                    _guildCatalog,
                    _channelChat);
            });
    connect(_voiceChatDelegate, &ChannelMessageItemDelegate::senderContextMenuRequested,
            this, [this](const QString &uid, const QString &name, const QPoint &pos) {
                emit memberContextMenuRequested(_guildId, uid, name, _voiceChannelId, pos);
            });
    connect(_voiceChatDelegate, &ChannelMessageItemDelegate::voiceInviteJoinRequested,
            this, [this](const QString &gId, const QString &cId) {
                const QString tg = gId.isEmpty() ? _guildId : gId;
                if (!tg.isEmpty() && !cId.isEmpty()) {
                    emit joinVoiceChannelRequested(tg, cId);
                }
            });
    connect(_voiceChatListView, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const auto [idx, globalPos] = ChannelUi::resolveContextMenuTarget(_voiceChatListView, pos);
        if (!idx.isValid() || !_voiceChatModel) return;
        const UnifiedChatMessage *msg = _voiceChatModel->itemAt(idx.row());
        if (!msg || msg->isDateDivider || msg->kind == QStringLiteral("system")) return;
        if (_voiceChatListView->viewport()->rect().contains(pos) &&
            _voiceChatDelegate->isPointOnAvatar(_voiceChatListView->visualRect(idx), idx, pos)) {
            emit memberContextMenuRequested(_guildId, msg->senderUserId, msg->senderNickname, _voiceChannelId, globalPos);
            return;
        }
        if (!msg->deleted) {
            ChannelContextMenus::popupMessageMoreMenu(
                this,
                globalPos,
                _guildId,
                _voiceChannelId,
                msg->messageId,
                msg->content,
                msg->pinned,
                msg->senderUserId,
                _guildCatalog,
                _channelChat);
        }
    });
    connect(_voiceChatListView->verticalScrollBar(), &QScrollBar::valueChanged,
            this, [this](int val) {
                auto *sb = _voiceChatListView->verticalScrollBar();
                if (sb && sb->maximum() > 0 && val <= 24 && _channelChat &&
                    !_guildId.isEmpty() && !_voiceChannelId.isEmpty() &&
                    !_channelChat->isLoadingHistory() &&
                    _channelChat->hasMoreHistory(_guildId, _voiceChannelId)) {
                    _channelChat->loadOlderHistory(_guildId, _voiceChannelId);
                }
            });

    vcLay->addWidget(_voiceChatListView, 1);

    _voiceChatComposer = new ChannelChatComposerWidget(_voiceChatCol);
    _voiceChatComposer->setVoiceInviteButtonVisible(false);
    connect(_voiceChatComposer, &ChannelChatComposerWidget::messageSubmitted,
            this, [this](const QString &text, const QString &replyToId, const QStringList &mentions) {
                if (_channelChat && !_guildId.isEmpty() && !_voiceChannelId.isEmpty()) {
                    _channelChat->sendTextMessage(_guildId, _voiceChannelId, text, replyToId, mentions);
                }
            });
    connect(_voiceChatComposer, &ChannelChatComposerWidget::imageSubmitted,
            this, [this](const QString &imageUrl, int imageWidth, int imageHeight, const QString &replyToId) {
                if (_channelChat && !_guildId.isEmpty() && !_voiceChannelId.isEmpty()) {
                    _channelChat->sendImageMessage(
                        _guildId, _voiceChannelId, imageUrl, imageWidth, imageHeight, QString(), replyToId);
                }
            });
    connect(_voiceChatComposer, &ChannelChatComposerWidget::stickerSubmitted,
            this, [this](const QString &stickerId, const QString &replyToId) {
                if (_channelChat && !_guildId.isEmpty() && !_voiceChannelId.isEmpty()) {
                    _channelChat->sendStickerMessage(_guildId, _voiceChannelId, stickerId, replyToId);
                }
            });
    vcLay->addWidget(_voiceChatComposer);

    root->addWidget(_voiceChatCol, 0);

    // Wire chat & voice updates
    if (_channelChat) {
        connect(_channelChat, &OpenMeeting::ChannelChatController::messagesChanged,
                this, [this](const QString &gId, const QString &cId) {
                    if (gId == _guildId && cId == _voiceChannelId) {
                        syncVoiceChannelChat();
                        if (isVisible() && _voiceChatVisible) {
                            markVoiceChatReadIfVisible();
                        }
                    }
                });
        connect(_channelChat, &OpenMeeting::ChannelChatController::messageAppended,
                this, [this](const QString &gId, const QString &cId, const OpenMeeting::ChannelMessage &msg) {
                    if (gId == _guildId && cId == _voiceChannelId) {
                        syncVoiceChannelChat();
                        if (isVisible() && _voiceChatVisible) {
                            _voiceChatHasUnread = false;
                            markVoiceChatReadIfVisible(msg.seq);
                        } else if (!_voiceChatVisible) {
                            const QString selfId = OpenMeeting::SessionManager::instance().userId();
                            if (selfId.isEmpty() || msg.senderUserId != selfId) {
                                _voiceChatHasUnread = true;
                                updateChatToggleButtonIcon();
                            }
                        }
                    }
                });
        connect(_channelChat, &OpenMeeting::ChannelChatController::messageUpdated,
                this, [this](const QString &gId, const QString &cId, const OpenMeeting::ChannelMessage &) {
                    if (gId == _guildId && cId == _voiceChannelId) {
                        syncVoiceChannelChat();
                    }
                });
        connect(_channelChat, &OpenMeeting::ChannelChatController::messageDeleted,
                this, [this](const QString &gId, const QString &cId, const QString &) {
                    if (gId == _guildId && cId == _voiceChannelId) {
                        syncVoiceChannelChat();
                    }
                });
    }

    if (_voiceSession) {
        connect(_voiceSession, &OpenMeeting::ChannelVoiceSessionController::stateChanged,
                this, [this](OpenMeeting::ChannelVoiceState st) {
                    if (st == OpenMeeting::ChannelVoiceState::Disconnected ||
                        st == OpenMeeting::ChannelVoiceState::Leaving) {
                        teardownVideoPipeline();
                    }
                });
    }

    retranslateUi();
    refreshTheme();
}

VoiceStageWorkspaceWidget::~VoiceStageWorkspaceWidget() {
    teardownVideoPipeline();
}

void VoiceStageWorkspaceWidget::setViewedVoiceChannel(
        const QString &guildId,
        const QString &voiceChannelId,
        const QString &lastTextChannelId,
        const QString &lastTextChannelName) {
    const bool channelChanged = (_guildId != guildId || _voiceChannelId != voiceChannelId);
    _guildId = guildId;
    _voiceChannelId = voiceChannelId;
    if (channelChanged && _voiceChatComposer) _voiceChatComposer->resetConversation();
    setLastTextChannelAnchor(lastTextChannelId, lastTextChannelName);

    bool chHasUnread = false;
    if (_guildCatalog && !_guildId.isEmpty() && !_voiceChannelId.isEmpty()) {
        if (const auto ch = _guildCatalog->findChannel(_guildId, _voiceChannelId)) {
            _voiceChannelName = ch->name;
            chHasUnread = ch->unreadCount > 0;
        }
    }

    if (channelChanged) {
        _focusedStreamUserId.clear();
        _wasLocalShareActive = false;
        _wasLocalCamActive = false;
        _lastUnsubscribedCatalogRevision = std::numeric_limits<uint64_t>::max();
        _lastSubmittedViewport.reset();
        if (_channelChat && !_guildId.isEmpty() && !_voiceChannelId.isEmpty()) {
            _channelChat->loadInitialHistory(_guildId, _voiceChannelId);
        }
    }
    if (isVisible() && _voiceChatVisible) {
        _voiceChatHasUnread = false;
        markVoiceChatReadIfVisible();
    } else if (!_voiceChatVisible) {
        _voiceChatHasUnread = chHasUnread;
    }
    updateChatToggleButtonIcon();
    syncVoiceChannelChat();
    layoutFloatingStageAnchors();
}

void VoiceStageWorkspaceWidget::setLastTextChannelAnchor(
        const QString &textChannelId,
        const QString &textChannelName) {
    _lastTextChannelId = textChannelId;
    _lastTextChannelName = textChannelName;
    if (_backToTextPillBtn) {
        const bool show = !_lastTextChannelId.isEmpty();
        _backToTextPillBtn->setVisible(show);
        if (show) {
            const QString label = _lastTextChannelName.trimmed().isEmpty()
                ? QCoreApplication::translate("MeetingUI", "< # Back to Text Channel")
                : QStringLiteral("< # %1").arg(_lastTextChannelName);
            _backToTextPillBtn->setText(label);
            if (isVisible() && _backToTextPillBtn->isVisible()) {
                _backToTextPillBtn->adjustSize();
            }
        }
    }
    layoutFloatingStageAnchors();
}

void VoiceStageWorkspaceWidget::setLayoutMode(VoiceStageLayoutMode mode) {
    if (_layoutMode == mode) {
        return;
    }
    _layoutMode = mode;
    refreshTheme();
    syncStageState(_lastSpeakingUserIds, _lastLocallyMutedUserIds);
}

VoiceStageWorkspaceWidget::ActiveStreamTarget VoiceStageWorkspaceWidget::resolveActiveStreamTarget(
        const std::vector<VoiceStageMemberEntry> &members) const {
    ActiveStreamTarget target;
    if (!_voiceSession || !_voiceSession->isInVoiceChannel() ||
        _voiceSession->activeGuildId() != _guildId ||
        _voiceSession->activeChannelId() != _voiceChannelId) {
        return target;
    }

    OpenMeeting::MeetingCoordinator *coord = _voiceSession->coordinator();
    if (!coord || !coord->isMeetingReady()) {
        return target;
    }

    const QString selfId = OpenMeeting::SessionManager::instance().userId();
    const auto localShare = _voiceSession->screenShareSnapshot();
    const bool localShareActive = (localShare.state == livekit::ScreenShareState::Active && localShare.preview);
    const bool localCamActive = _voiceSession->isCameraEnabled() && coord->localVideoSource() != nullptr;

    // Collect remote presentations with active un-muted video tracks
    const auto presentations = coord->participantPresentations();

    auto matchForUser = [&](const QString &uid, bool requireScreenShare) -> ActiveStreamTarget {
        ActiveStreamTarget res;
        if (uid == selfId) {
            if (localShareActive && (requireScreenShare || !localCamActive)) {
                res.valid = true;
                res.isLocalScreenShare = true;
                res.isScreenShare = true;
                res.hasSystemAudio = (localShare.audio_state == livekit::ScreenShareAudioState::Active &&
                                      !localShare.audio_muted);
                res.userId = selfId;
                res.displayName = OpenMeeting::SessionManager::instance().nickname();
                res.title = QString::fromStdString(localShare.source_title);
                res.qualityText = localShare.applied_quality
                    ? QStringLiteral("%1p · %2fps")
                          .arg(localShare.applied_quality->height)
                          .arg(localShare.applied_quality->quality.fps)
                    : QCoreApplication::translate("MeetingUI", "HD Share");
                res.renderKey = "local_screen_share";
                return res;
            }
            if (!requireScreenShare && localCamActive) {
                res.valid = true;
                res.isLocalCamera = true;
                res.userId = selfId;
                res.displayName = OpenMeeting::SessionManager::instance().nickname();
                res.title = QCoreApplication::translate("MeetingUI", "Camera Video");
                res.qualityText = QCoreApplication::translate("MeetingUI", "Local Camera");
                res.renderKey = "local_camera";
                return res;
            }
            return res;
        }

        const auto memberIt = std::find_if(members.begin(), members.end(), [&uid](const auto &m) {
            return m.userId == uid;
        });
        const bool memberShowsShare = (memberIt != members.end() && memberIt->screenSharing);
        const bool memberShowsCam = (memberIt != members.end() && memberIt->cameraOn);

        for (const auto &pres : presentations) {
            if (pres.participant.identity != uid) continue;
            for (const auto &vt : pres.videoTracks) {
                if (!vt.track || vt.muted) continue;
                const bool isShare = (vt.track->source() == livekit::TrackSource::ScreenShareVideo);
                if (requireScreenShare && !isShare) continue;
                res.valid = true;
                res.isScreenShare = isShare;
                res.hasSystemAudio = pres.participant.hasScreenShareAudio &&
                    !pres.participant.isScreenShareAudioMuted;
                res.userId = uid;
                res.displayName = pres.participant.name.trimmed().isEmpty() ? uid : pres.participant.name;
                res.title = isShare
                    ? QCoreApplication::translate("MeetingUI", "Screen Share")
                    : QCoreApplication::translate("MeetingUI", "Camera");
                res.qualityText = isShare
                    ? QCoreApplication::translate("MeetingUI", "Original · High FPS")
                    : QCoreApplication::translate("MeetingUI", "HD Video");
                res.renderKey = vt.track->sid().empty()
                    ? (uid.toStdString() + (isShare ? ":share" : ":cam"))
                    : vt.track->sid();
                res.remoteTrackKey = vt.key;
                res.remoteTrackTicket = vt.ticket;
                res.remoteBindingKey = vt.mediaBindingKey;
                res.remoteBindingTicket = vt.mediaBindingTicket;
                res.remoteTrack = vt.track;
                return res;
            }
            // With auto_subscribe = false and pure-voice remote_video_enabled = false,
            // published remote tracks are not yet in pres.videoTracks until we submit a
            // participant-scoped ViewportIntent requesting subscription.
            const bool publishedMatches = requireScreenShare
                ? (pres.participant.hasPublishedScreenShare || memberShowsShare)
                : (pres.participant.hasPublishedCamera || memberShowsCam);
            if (publishedMatches) {
                res.valid = true;
                res.awaitingRemoteSubscription = true;
                res.isScreenShare = requireScreenShare;
                res.hasSystemAudio = pres.participant.hasScreenShareAudio &&
                    !pres.participant.isScreenShareAudioMuted;
                res.userId = uid;
                res.displayName = pres.participant.name.trimmed().isEmpty() ? uid : pres.participant.name;
                res.title = requireScreenShare
                    ? QCoreApplication::translate("MeetingUI", "Screen Share")
                    : QCoreApplication::translate("MeetingUI", "Camera");
                res.qualityText = requireScreenShare
                    ? QCoreApplication::translate("MeetingUI", "Original · High FPS")
                    : QCoreApplication::translate("MeetingUI", "HD Video");
                res.renderKey = uid.toStdString() + (requireScreenShare ? ":share_pending" : ":cam_pending");
                res.remoteTrackKey = livekit::TrackKey{
                    pres.participant.participantKey,
                    0,
                    requireScreenShare ? std::string{} : std::string("@camera"),
                };
                return res;
            }
        }
        return res;
    };

    // Strictly opt-in (Oopz / Discord / KOOK style): only render the explicitly
    // watched member stream; never auto-subscribe or auto-expand remote streams!
    if (!_focusedStreamUserId.isEmpty()) {
        target = matchForUser(_focusedStreamUserId, true);
        if (target.valid) return target;
        target = matchForUser(_focusedStreamUserId, false);
        if (target.valid) return target;
    }

    return target;
}

void VoiceStageWorkspaceWidget::ensureVideoPipeline() {
    if (!_renderSession) {
        _renderSession = std::make_unique<livekit::render::VideoRenderSession>(
            [this](const std::string &key,
                   const QImage &image,
                   livekit::render::VideoRenderFrame::Ptr) {
                if (key == _activeRenderKey && !_usingGpuBackend.load(std::memory_order_acquire)) {
                    _videoViewportHost->setFrame(image);
                }
            });
    }

    if (!_videoCanvas && _videoViewportHost) {
        _videoCanvas = livekit::render::CreateVideoCanvas(_videoViewportHost, &_renderDiagnostics);
        if (_videoCanvas) {
            Style::setSurfaceRole(*_videoCanvas, Style::SurfaceRole::MediaCanvasExcluded);
            _videoCanvas->setGeometry(_videoViewportHost->rect());
            _videoCanvas->show();
            connect(_videoCanvas, &livekit::render::VideoCanvas::rendererInitialized,
                    this, &VoiceStageWorkspaceWidget::activateGpuBackendOnCanvasReady,
                    Qt::QueuedConnection);
            connect(_videoCanvas, &livekit::render::VideoCanvas::rendererUnavailable,
                    this, &VoiceStageWorkspaceWidget::fallbackToCpuVideoBackend,
                    Qt::QueuedConnection);
            if (_videoCanvas->rendererReady()) {
                activateGpuBackendOnCanvasReady();
            }
        }
    }

    if (!_renderPullTimer.isActive()) {
        _renderPullTimer.start();
    }
}

void VoiceStageWorkspaceWidget::teardownVideoPipeline() {
    if (_renderPullTimer.isActive()) {
        _renderPullTimer.stop();
    }
    _usingGpuBackend.store(false, std::memory_order_release);
    if (_renderSession) {
        _renderSession->DetachLocalSource();
        _renderSession->Deactivate();
        _renderSession.reset();
    }
    if (_videoCanvas) {
        auto *retiringCanvas = _videoCanvas;
        _videoCanvas = nullptr;
        disconnect(retiringCanvas, nullptr, this, nullptr);
        retiringCanvas->clearUsers();
        retiringCanvas->shutdownRenderer();
        retiringCanvas->hide();
        MeetingUI::Platform::DisconnectUiaForWidgetTree(retiringCanvas);
        retiringCanvas->deleteLater();
        MeetingUI::Platform::ScheduleUiaIdleCleanup();
    }
    if (_videoViewportHost) {
        _videoViewportHost->clearFrame();
    }
    _hudBoundSharerUserId.clear();
    _localSharePreviewDelivered = false;
    _localSharePreviewGeneration = 0;
    std::string{}.swap(_activeRenderKey);
}

void VoiceStageWorkspaceWidget::submitViewportIntentIfChanged(
        OpenMeeting::MeetingCoordinator *coord,
        livekit::ViewportIntent intent) {
    if (!coord || !coord->isMeetingReady()) {
        return;
    }
    if (_lastSubmittedViewport &&
        _lastSubmittedViewport->coordinator_session == intent.coordinator_session &&
        _lastSubmittedViewport->mode == intent.mode &&
        _lastSubmittedViewport->selected_share == intent.selected_share &&
        _lastSubmittedViewport->pinned == intent.pinned &&
        _lastSubmittedViewport->stage_rect == intent.stage_rect &&
        _lastSubmittedViewport->remote_video_enabled == intent.remote_video_enabled &&
        _lastSubmittedViewport->window_visible == intent.window_visible &&
        _lastSubmittedViewport->minimized == intent.minimized) {
        return;
    }
    intent.view_revision = ++_viewportViewRevision;
    _lastSubmittedViewport = intent;
    coord->submitViewportIntent(std::move(intent));
}

void VoiceStageWorkspaceWidget::submitHiddenViewportIntent() {
    _remoteViewportSubscribed = false;
    if (!_voiceSession || !_voiceSession->isInVoiceChannel()) {
        return;
    }
    OpenMeeting::MeetingCoordinator *coord = _voiceSession->coordinator();
    if (!coord || !coord->isMeetingReady()) {
        return;
    }
    uint64_t coordSession = 0;
    for (const auto &p : coord->participantPresentations()) {
        if (p.coordinatorSession != 0) {
            coordSession = p.coordinatorSession;
            break;
        }
    }
    livekit::ViewportIntent intent;
    intent.coordinator_session = coordSession;
    intent.catalog_revision = coord->remoteVideoTracksRevision();
    intent.mode = livekit::VideoLayoutMode::Speaker;
    intent.stage_rect = {0, 0, 0, 0};
    intent.device_pixel_ratio = devicePixelRatioF();
    intent.remote_video_enabled = false;
    intent.window_visible = false;
    intent.minimized = window() ? window()->isMinimized() : false;
    submitViewportIntentIfChanged(coord, std::move(intent));
}

void VoiceStageWorkspaceWidget::syncVideoCanvasGeometryAndTiles() {
    if (!_videoCanvas || !_videoViewportHost) {
        return;
    }
    const QRect vpRect = _videoViewportHost->rect();
    _videoCanvas->setGeometry(vpRect);
    if (!_activeRenderKey.empty()) {
        const int tileW = std::max(1, vpRect.width());
        const int tileH = std::max(1, vpRect.height());
        std::vector<livekit::render::VideoTileRect> tiles;
        tiles.push_back({
            _activeRenderKey,
            0, 0, tileW, tileH,
            false, 0.0f, true,
            livekit::render::VideoClipRect{0, 0, tileW, tileH}
        });
        _videoCanvas->setTilesLayout(tiles);
    }
}

void VoiceStageWorkspaceWidget::activateGpuBackendOnCanvasReady() {
    if (!_videoCanvas || !_renderSession) {
        return;
    }
    _renderSession->UseGpuBackend(
        [this](const std::string &renderKey, livekit::render::VideoRenderFrame::Ptr frame) {
            if (_videoCanvas) {
                _videoCanvas->updateFrame(renderKey, std::move(frame));
            }
        },
        _videoCanvas->usesDx11());
    _usingGpuBackend.store(true, std::memory_order_release);
    _localSharePreviewDelivered = false;
    if (_videoViewportHost) {
        _videoViewportHost->clearFrame();
    }
    syncVideoCanvasGeometryAndTiles();
    if (_activeRenderKey == "local_screen_share" && _voiceSession) {
        const auto snap = _voiceSession->screenShareSnapshot();
        if (snap.state == livekit::ScreenShareState::Active && snap.preview) {
            _localSharePreviewGeneration = snap.preview->generation();
            snap.preview->RequestPreviewRefresh(snap.preview->generation());
        }
    }
    onVideoRenderTick();
}

void VoiceStageWorkspaceWidget::fallbackToCpuVideoBackend() {
    _usingGpuBackend.store(false, std::memory_order_release);
    _localSharePreviewDelivered = false;
    if (_renderSession) {
        _renderSession->UseQtCpuBackend();
    }
    if (_videoCanvas) {
        _videoCanvas->clearUsers();
        _videoCanvas->shutdownRenderer();
        _videoCanvas->hide();
    }
    if (_activeRenderKey == "local_screen_share" && _voiceSession) {
        const auto snap = _voiceSession->screenShareSnapshot();
        if (snap.state == livekit::ScreenShareState::Active && snap.preview) {
            _localSharePreviewGeneration = snap.preview->generation();
            snap.preview->RequestPreviewRefresh(snap.preview->generation());
        }
    }
    onVideoRenderTick();
}

void VoiceStageWorkspaceWidget::syncVideoPipelineBindings(const ActiveStreamTarget &target) {
    if (!target.valid || !_voiceSession || !_voiceSession->coordinator() || !isVisible()) {
        const bool hadRemote = _remoteViewportSubscribed;
        teardownVideoPipeline();
        if (hadRemote || !isVisible()) {
            submitHiddenViewportIntent();
        }
        return;
    }

    ensureVideoPipeline();
    const bool keyChanged = (_activeRenderKey != target.renderKey);
    _activeRenderKey = target.renderKey;

    auto *coord = _voiceSession->coordinator();

    // Update HUD overlay
    const QString titleStr = target.title.trimmed().isEmpty()
        ? target.displayName
        : QStringLiteral("%1 · %2").arg(target.displayName, target.title);
    _hudStreamTitleLabel->setText(titleStr);
    _hudQualityTag->setText(target.qualityText);
    _hudProcessAudioTag->setVisible(target.hasSystemAudio);

    const QString selfId = OpenMeeting::SessionManager::instance().userId();
    const bool showVol = !target.userId.isEmpty() && target.userId != selfId;
    _hudStreamVolumeSlider->setVisible(showVol);
    _hudStreamVolumeValLabel->setVisible(showVol);
    if (showVol && _hudBoundSharerUserId != target.userId) {
        _hudBoundSharerUserId = target.userId;
        const int vol = _voiceSession->participantVolumePercent(target.userId);
        const QSignalBlocker blocker(_hudStreamVolumeSlider);
        _hudStreamVolumeSlider->setValue(vol);
        _hudStreamVolumeValLabel->setText(QStringLiteral("%1%").arg(vol));
    }

    // Configure VideoCanvas single 16:9 stage tile
    syncVideoCanvasGeometryAndTiles();

    // Bind local or remote source into VideoRenderSession
    if (target.isLocalCamera) {
        _localSharePreviewDelivered = false;
        _localSharePreviewGeneration = 0;
        if (_remoteViewportSubscribed) {
            submitHiddenViewportIntent();
        }
        _renderSession->ApplySelection(0, ++_selectionPolicyRevision, {});
        _renderSession->AttachLocalSource(coord->localVideoSource(), target.renderKey);
    } else if (target.isLocalScreenShare) {
        if (_remoteViewportSubscribed) {
            submitHiddenViewportIntent();
        }
        _renderSession->DetachLocalSource();
        _renderSession->ApplySelection(0, ++_selectionPolicyRevision, {});
        const auto snap = _voiceSession->screenShareSnapshot();
        if (snap.state == livekit::ScreenShareState::Active && snap.preview) {
            const uint64_t gen = snap.preview->generation();
            if (keyChanged || !_localSharePreviewDelivered || _localSharePreviewGeneration != gen) {
                _localSharePreviewDelivered = false;
                _localSharePreviewGeneration = gen;
                snap.preview->RequestPreviewRefresh(gen);
            }
        } else {
            _localSharePreviewDelivered = false;
            _localSharePreviewGeneration = 0;
        }
        if (!_videoCanvas || !_videoCanvas->rendererPending()) {
            onVideoRenderTick();
        }
    } else if (target.remoteTrack) {
        _localSharePreviewDelivered = false;
        _localSharePreviewGeneration = 0;
        _renderSession->DetachLocalSource();
        uint64_t coordSession = 0;
        for (const auto &p : coord->participantPresentations()) {
            if (p.coordinatorSession != 0) {
                coordSession = p.coordinatorSession;
                break;
            }
        }
        livekit::render::VideoRenderSession::RemoteTrackSelection sel;
        sel.key = target.remoteTrackKey;
        sel.ticket = target.remoteTrackTicket;
        sel.media_binding_key = target.remoteBindingKey;
        sel.media_binding_ticket = target.remoteBindingTicket;
        sel.track = target.remoteTrack;
        sel.identity = target.userId.toStdString();
        sel.render_key = target.renderKey;
        _renderSession->ApplySelection(coordSession, ++_selectionPolicyRevision, {std::move(sel)});

        // Submit ViewportIntent so SFU subscribes and streams the high-res layer
        _remoteViewportSubscribed = true;
        livekit::ViewportIntent intent;
        intent.coordinator_session = coordSession;
        intent.catalog_revision = coord->remoteVideoTracksRevision();
        intent.mode = livekit::VideoLayoutMode::Speaker;
        if (target.isScreenShare) {
            intent.selected_share = target.remoteTrackKey;
        } else {
            intent.pinned = target.remoteTrackKey;
        }
        intent.stage_rect = {
            0, 0,
            std::max(320, _videoViewportHost->width()),
            std::max(180, _videoViewportHost->height())
        };
        intent.device_pixel_ratio = devicePixelRatioF();
        intent.remote_video_enabled = true;
        intent.window_visible = isVisible();
        intent.minimized = window() ? window()->isMinimized() : false;
        submitViewportIntentIfChanged(coord, std::move(intent));
    } else if (target.awaitingRemoteSubscription) {
        _localSharePreviewDelivered = false;
        _localSharePreviewGeneration = 0;
        _renderSession->DetachLocalSource();
        uint64_t coordSession = 0;
        for (const auto &p : coord->participantPresentations()) {
            if (p.coordinatorSession != 0) {
                coordSession = p.coordinatorSession;
                break;
            }
        }
        _renderSession->ApplySelection(coordSession, ++_selectionPolicyRevision, {});

        _remoteViewportSubscribed = true;
        livekit::ViewportIntent intent;
        intent.coordinator_session = coordSession;
        intent.catalog_revision = coord->remoteVideoTracksRevision();
        intent.mode = livekit::VideoLayoutMode::Speaker;
        if (target.isScreenShare) {
            intent.selected_share = target.remoteTrackKey;
        } else {
            intent.pinned = target.remoteTrackKey;
        }
        intent.stage_rect = {
            0, 0,
            std::max(320, _videoViewportHost->width()),
            std::max(180, _videoViewportHost->height())
        };
        intent.device_pixel_ratio = devicePixelRatioF();
        intent.remote_video_enabled = true;
        intent.window_visible = isVisible();
        intent.minimized = window() ? window()->isMinimized() : false;
        submitViewportIntentIfChanged(coord, std::move(intent));
    }
}

void VoiceStageWorkspaceWidget::onVideoRenderTick() {
    if (!isVisible() || !_renderSession || !_voiceSession) {
        return;
    }
    // Avoid draining frames into the hidden CPU fallback surface while an
    // asynchronous GPU VideoCanvas is still initializing its swapchain.
    const bool gpuPending = _videoCanvas && _videoCanvas->rendererPending() &&
        !_usingGpuBackend.load(std::memory_order_acquire);
    if (!gpuPending) {
        _renderSession->RenderLatestFrames();
    }

    // Pull local screen-share mailbox preview if local share is the active stage stream
    if (!gpuPending && _activeRenderKey == "local_screen_share") {
        const auto snap = _voiceSession->screenShareSnapshot();
        if (snap.state == livekit::ScreenShareState::Active && snap.preview) {
            using PreviewTarget = livekit::render::VideoRenderRouter::PreviewTarget;
            const uint64_t gen = snap.preview->generation();
            if (_localSharePreviewGeneration != gen) {
                _localSharePreviewGeneration = gen;
                _localSharePreviewDelivered = false;
            }
            const bool dx11 = _videoCanvas && _videoCanvas->usesDx11() &&
                _usingGpuBackend.load(std::memory_order_acquire);
            auto frame = snap.preview->TakePreview(
                "screen",
                gen,
                dx11 ? PreviewTarget::Dx11 : PreviewTarget::Cpu);
            if (frame) {
                _localSharePreviewDelivered = true;
                _renderSession->RenderFrame(_activeRenderKey, std::move(frame));
            } else if (!_localSharePreviewDelivered) {
                snap.preview->RequestPreviewRefresh(gen);
            }
        }
    }
}

void VoiceStageWorkspaceWidget::syncStageState(
        const QSet<QString> &speakingUserIds,
        const QSet<QString> &locallyMutedUserIds) {
    _lastSpeakingUserIds = speakingUserIds;
    _lastLocallyMutedUserIds = locallyMutedUserIds;
    const QString selfId = OpenMeeting::SessionManager::instance().userId();
    std::vector<VoiceStageMemberEntry> members;

    if (_guildCatalog && !_guildId.isEmpty() && !_voiceChannelId.isEmpty()) {
        if (const auto ch = _guildCatalog->findChannel(_guildId, _voiceChannelId)) {
            _voiceChannelName = ch->name;
            if (!_voiceChatVisible) {
                const bool nextUnread = ch->unreadCount > 0;
                if (_voiceChatHasUnread != nextUnread) {
                    _voiceChatHasUnread = nextUnread;
                    updateChatToggleButtonIcon();
                }
            }
        }
        const auto voiceStates = _guildCatalog->voiceStatesForChannel(_guildId, _voiceChannelId);
        members.reserve(voiceStates.size());
        for (const auto &vs : voiceStates) {
            VoiceStageMemberEntry e;
            e.userId = vs.userId;
            e.isSelf = (!selfId.isEmpty() && vs.userId == selfId);
            e.displayName = e.isSelf
                ? QCoreApplication::translate("MeetingUI", "%1 (Me)").arg(vs.displayName())
                : vs.displayName();
            e.roleBadge = vs.roleBadge;
            e.speaking = speakingUserIds.contains(vs.userId);
            e.selfMuted = vs.selfMuted;
            e.selfDeafened = vs.selfDeafened;
            e.serverMuted = vs.serverMuted;
            e.locallyMuted = locallyMutedUserIds.contains(vs.userId);
            e.screenSharing = vs.screenSharing;
            e.shareTitle = vs.shareTitle;
            e.cameraOn = vs.cameraOn;
            members.push_back(std::move(e));
        }
    }

    std::sort(members.begin(), members.end(), [](const auto &a, const auto &b) {
        if (a.isSelf != b.isSelf) return a.isSelf;
        if (a.screenSharing != b.screenSharing) return a.screenSharing;
        return a.userId < b.userId;
    });

    const QString chTitle = _voiceChannelName.isEmpty()
        ? QCoreApplication::translate("MeetingUI", "Voice Channel")
        : _voiceChannelName;
    _stageTitleLabel->setText(QStringLiteral("%1 - %2").arg(chTitle).arg(members.size()));

    // Self-share convenience: auto-preview own stream once when local user starts
    // sharing/camera, while still allowing them to click "Stop Watching" without re-popping.
    const bool inViewedVoice = _voiceSession && _voiceSession->isInVoiceChannel() &&
        _voiceSession->activeGuildId() == _guildId &&
        _voiceSession->activeChannelId() == _voiceChannelId;
    OpenMeeting::MeetingCoordinator *coord = inViewedVoice ? _voiceSession->coordinator() : nullptr;
    const bool localShareActive = inViewedVoice && coord && coord->isMeetingReady() &&
        _voiceSession->screenShareSnapshot().state == livekit::ScreenShareState::Active &&
        _voiceSession->screenShareSnapshot().preview != nullptr;
    const bool localCamActive = inViewedVoice && coord && coord->isMeetingReady() &&
        _voiceSession->isCameraEnabled() && coord->localVideoSource() != nullptr;

    if (!inViewedVoice) {
        _wasLocalShareActive = false;
        _wasLocalCamActive = false;
        _lastUnsubscribedCatalogRevision = std::numeric_limits<uint64_t>::max();
        _lastSubmittedViewport.reset();
    } else {
        if (((!_wasLocalShareActive && localShareActive) || (!_wasLocalCamActive && localCamActive)) &&
            _focusedStreamUserId.isEmpty() && !selfId.isEmpty()) {
            _focusedStreamUserId = selfId;
        }
        _wasLocalShareActive = localShareActive;
        _wasLocalCamActive = localCamActive;
    }

    // Validate watched member against presence/tracks without prematurely clearing during room connect
    if (!_focusedStreamUserId.isEmpty() && inViewedVoice) {
        const bool watchingSelf = (!selfId.isEmpty() && _focusedStreamUserId == selfId);
        const auto memberIt = std::find_if(members.begin(), members.end(), [this](const auto &m) {
            return m.userId == _focusedStreamUserId;
        });
        if (watchingSelf) {
            if (!localShareActive && !localCamActive && coord && coord->isMeetingReady()) {
                _focusedStreamUserId.clear();
            }
        } else if (!members.empty() && memberIt == members.end()) {
            _focusedStreamUserId.clear();
        } else if (memberIt != members.end() && !memberIt->screenSharing && !memberIt->cameraOn &&
                   coord && coord->isMeetingReady()) {
            if (!resolveActiveStreamTarget(members).valid) {
                _focusedStreamUserId.clear();
            }
        }
    }

    _tileModel->setMembers(members, _focusedStreamUserId);
    _pureVoiceHero->setMembers(members);

    if (_allMembersDrawerBtn) {
        const QString arrow = _allMembersDrawerVisible ? QStringLiteral("▼") : QStringLiteral("▲");
        _allMembersDrawerBtn->setText(
            QCoreApplication::translate("MeetingUI", "%1 All Members (%2)").arg(arrow).arg(members.size()));
        if (isVisible() && _allMembersDrawerBtn->isVisible()) {
            _allMembersDrawerBtn->adjustSize();
        }
    }

    const ActiveStreamTarget streamTarget = resolveActiveStreamTarget(members);
    const bool gridMode = (_layoutMode == VoiceStageLayoutMode::GridView);
    const bool focusMode = (_layoutMode == VoiceStageLayoutMode::ShareFocus);
    const bool anyStreamAvailable = localShareActive || localCamActive ||
        std::any_of(members.begin(), members.end(), [](const auto &m) {
            return m.screenSharing || m.cameraOn;
        });

    if (!streamTarget.valid) {
        // Pure Voice State: strictly tear down and keep zero VideoCanvas + zero remote SFU video!
        const bool hadRemote = _remoteViewportSubscribed;
        teardownVideoPipeline();
        if (inViewedVoice && coord && coord->isMeetingReady()) {
            const uint64_t catalogRev = coord->remoteVideoTracksRevision();
            if (hadRemote || _lastUnsubscribedCatalogRevision != catalogRev) {
                submitHiddenViewportIntent();
                _lastUnsubscribedCatalogRevision = catalogRev;
            }
        } else if (hadRemote) {
            submitHiddenViewportIntent();
        }
        _videoShareSection->hide();

        if (gridMode || anyStreamAvailable) {
            _pureVoiceHero->hide();
            _tileDelegate->setGridFullSize(true);
            _tileListView->setWrapping(true);
            _tileListView->setMinimumHeight(200);
            _tileListView->setMaximumHeight(QWIDGETSIZE_MAX);
            _tileListView->show();
        } else {
            _tileListView->hide();
            _pureVoiceHero->show();
        }
    } else if (gridMode) {
        _lastUnsubscribedCatalogRevision = std::numeric_limits<uint64_t>::max();
        // Grid mode with active stream: show VideoShareSection above wrapped tiles or tear down if pure grid
        _pureVoiceHero->hide();
        _tileDelegate->setGridFullSize(false);
        _tileListView->setWrapping(false);
        _tileListView->setFixedHeight(124);
        _tileListView->show();
        _videoShareSection->show();
        if (_stageBodyHost && _stageBodyHost->layout()) {
            _stageBodyHost->layout()->activate();
        }
        syncVideoPipelineBindings(streamTarget);
    } else {
        _lastUnsubscribedCatalogRevision = std::numeric_limits<uint64_t>::max();
        // Free Mode or Share Focus with active stream
        _pureVoiceHero->hide();
        if (focusMode) {
            _tileListView->hide();
        } else {
            _tileDelegate->setGridFullSize(false);
            _tileListView->setWrapping(false);
            _tileListView->setFixedHeight(124);
            _tileListView->show();
        }
        _videoShareSection->show();
        if (_stageBodyHost && _stageBodyHost->layout()) {
            _stageBodyHost->layout()->activate();
        }
        syncVideoPipelineBindings(streamTarget);
    }

    layoutFloatingStageAnchors();
}

void VoiceStageWorkspaceWidget::handleBackgroundVoiceUpdate(
        const QSet<QString> &speakingUserIds,
        const QSet<QString> &locallyMutedUserIds,
        bool inVoiceChannel) {
    if (!inVoiceChannel) {
        _lastSpeakingUserIds.clear();
        _lastLocallyMutedUserIds.clear();
        _focusedStreamUserId.clear();
        _remoteViewportSubscribed = false;
        _wasLocalShareActive = false;
        _wasLocalCamActive = false;
        _lastUnsubscribedCatalogRevision = std::numeric_limits<uint64_t>::max();
        _lastSubmittedViewport.reset();
        teardownVideoPipeline();
        if (_videoShareSection && !_videoShareSection->isHidden()) {
            _videoShareSection->hide();
        }
        return;
    }
    _lastSpeakingUserIds = speakingUserIds;
    _lastLocallyMutedUserIds = locallyMutedUserIds;
    const bool hadPipeline = (_videoCanvas != nullptr || _renderSession != nullptr || _remoteViewportSubscribed);
    teardownVideoPipeline();
    if (hadPipeline) {
        submitHiddenViewportIntent();
    }
    const ActiveStreamTarget target = resolveActiveStreamTarget(
        _tileModel ? _tileModel->members() : std::vector<VoiceStageMemberEntry>{});
    if (!target.valid) {
        _focusedStreamUserId.clear();
        if (_videoShareSection && !_videoShareSection->isHidden()) {
            _videoShareSection->hide();
        }
    }
}

void VoiceStageWorkspaceWidget::syncVoiceChannelChat() {
    _voiceChatModel->setSelfUserId(OpenMeeting::SessionManager::instance().userId());
    const QString chTitle = _voiceChannelName.isEmpty()
        ? QCoreApplication::translate("MeetingUI", "Voice Channel Chat")
        : QStringLiteral("# %1").arg(_voiceChannelName);
    _voiceChatTitleLabel->setText(chTitle);
    _voiceChatComposer->setPlaceholderText(
        QCoreApplication::translate("MeetingUI", "Message this voice channel..."));

    if (!_channelChat || _guildId.isEmpty() || _voiceChannelId.isEmpty()) {
        _voiceChatModel->clearMessages();
        return;
    }

    auto *sb = _voiceChatListView->verticalScrollBar();
    const bool nearBottom = !sb || (sb->maximum() - sb->value() <= 48);
    _voiceChatModel->setChannelMessages(
        _channelChat->messagesForChannel(_guildId, _voiceChannelId),
        _guildId);
    if (nearBottom) {
        _voiceChatListView->scrollToBottom();
    }
}

void VoiceStageWorkspaceWidget::markVoiceChatReadIfVisible(qint64 minSeq) {
    if (!isVisible() || !_voiceChatVisible || !_guildCatalog ||
        _guildId.isEmpty() || _voiceChannelId.isEmpty()) {
        return;
    }
    qint64 maxSeq = minSeq;
    if (_channelChat) {
        for (const auto &m : _channelChat->messagesForChannel(_guildId, _voiceChannelId)) {
            if (m.seq > maxSeq) {
                maxSeq = m.seq;
            }
        }
    }
    if (const auto ch = _guildCatalog->findChannel(_guildId, _voiceChannelId)) {
        if (ch->lastMsgSeq > maxSeq) {
            maxSeq = ch->lastMsgSeq;
        }
    }
    if (maxSeq > 0) {
        _guildCatalog->markChannelReadLocal(_guildId, _voiceChannelId, maxSeq);
    }
}

void VoiceStageWorkspaceWidget::updateChatToggleButtonIcon() {
    if (!_topChatToggleBtn) {
        return;
    }
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = devicePixelRatioF();
    const bool showDot = _voiceChatHasUnread && !_voiceChatVisible;
    if (!showDot) {
        _topChatToggleBtn->setIcon(QIcon(_icons.pixmap(
            ChannelUi::Glyph::ChatBubble, 14, _voiceChatVisible ? pal.limeInk : pal.textSecondary, dpr)));
        _topChatToggleBtn->setIconSize(QSize(14, 14));
        return;
    }

    const int logical = 18;
    const qreal scale = std::max<qreal>(1.0, dpr);
    QPixmap pix(static_cast<int>(logical * scale), static_cast<int>(logical * scale));
    pix.setDevicePixelRatio(scale);
    pix.fill(Qt::transparent);

    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QPixmap &bubble = _icons.pixmap(ChannelUi::Glyph::ChatBubble, 14, pal.textPrimary, scale);
    p.drawPixmap(1, 2, bubble);

    const QRectF dotRect(logical - 6.5, 0.5, 6.0, 6.0);
    p.setBrush(pal.danger);
    p.setPen(QPen(pal.cardBg, 1.2));
    p.drawEllipse(dotRect);

    _topChatToggleBtn->setIcon(QIcon(pix));
    _topChatToggleBtn->setIconSize(QSize(18, 18));
}

void VoiceStageWorkspaceWidget::insertMentionIntoVoiceChat(
        const QString &displayName,
        const QString &userId) {
    setVoiceChatVisible(true);
    if (_voiceChatComposer) {
        _voiceChatComposer->insertMention(displayName, userId);
    }
}

void VoiceStageWorkspaceWidget::setVoiceChatVisible(bool visible) {
    if (_voiceChatVisible == visible) {
        if (visible) {
            markVoiceChatReadIfVisible();
        }
        return;
    }
    _voiceChatVisible = visible;
    if (_voiceChatCol) {
        _voiceChatCol->setVisible(visible);
    }
    if (visible) {
        _voiceChatHasUnread = false;
        syncVoiceChannelChat();
        markVoiceChatReadIfVisible();
    }
    refreshTheme();
    layoutFloatingStageAnchors();
}

void VoiceStageWorkspaceWidget::focusVoiceChatInput() {
    if (_voiceChatVisible && _voiceChatComposer) {
        _voiceChatComposer->focusInput();
    }
}

void VoiceStageWorkspaceWidget::watchMemberStream(const QString &userId) {
    const QString clean = userId.trimmed();
    if (clean.isEmpty()) {
        return;
    }
    _focusedStreamUserId = clean;
    if (_tileModel) {
        _tileModel->setFocusedUserId(_focusedStreamUserId);
    }
    syncStageState(_lastSpeakingUserIds, _lastLocallyMutedUserIds);
}

void VoiceStageWorkspaceWidget::clearWatchedStream() {
    if (_focusedStreamUserId.isEmpty()) {
        return;
    }
    _focusedStreamUserId.clear();
    if (_tileModel) {
        _tileModel->setFocusedUserId(QString());
    }
    syncStageState(_lastSpeakingUserIds, _lastLocallyMutedUserIds);
}

void VoiceStageWorkspaceWidget::toggleWatchMemberStream(const QString &userId) {
    const QString clean = userId.trimmed();
    if (clean.isEmpty()) {
        return;
    }
    if (_focusedStreamUserId == clean) {
        clearWatchedStream();
    } else {
        watchMemberStream(clean);
    }
}

bool VoiceStageWorkspaceWidget::eventFilter(QObject *watched, QEvent *event) {
    if (!event || event->type() != QEvent::KeyPress) {
        return QWidget::eventFilter(watched, event);
    }
    auto *ke = static_cast<QKeyEvent *>(event);
    if (ke->isAutoRepeat()) {
        return QWidget::eventFilter(watched, event);
    }
    const bool isMenu = (ke->key() == Qt::Key_Menu ||
        (ke->key() == Qt::Key_F10 && (ke->modifiers() & Qt::ShiftModifier)));
    const bool isActivate = (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter || ke->key() == Qt::Key_Space);

    if ((watched == _tileListView || watched == _drawerListView) && (isMenu || isActivate)) {
        auto *view = qobject_cast<QListView *>(watched);
        if (view) {
            const QModelIndex idx = view->currentIndex();
            if (idx.isValid()) {
                const QString uid = idx.data(StageMemberUserIdRole).toString();
                const QString name = idx.data(StageMemberDisplayNameRole).toString();
                if (watched == _tileListView && isActivate) {
                    if (idx.data(StageMemberScreenSharingRole).toBool() ||
                        idx.data(StageMemberCameraOnRole).toBool()) {
                        toggleWatchMemberStream(uid);
                    }
                    return true;
                }
                const QRect vr = view->visualRect(idx);
                const QPoint globalPos = view->viewport()->mapToGlobal(
                    vr.isValid() ? vr.center() : view->viewport()->rect().center());
                emit memberContextMenuRequested(_guildId, uid, name, _voiceChannelId, globalPos);
                return true;
            }
        }
    } else if (watched == _voiceChatListView && isMenu && _voiceChatListView && _voiceChatModel) {
        const QModelIndex idx = _voiceChatListView->currentIndex();
        if (idx.isValid()) {
            const UnifiedChatMessage *msg = _voiceChatModel->itemAt(idx.row());
            if (msg && !msg->isDateDivider && msg->kind != QStringLiteral("system") && !msg->deleted) {
                const QRect vr = _voiceChatListView->visualRect(idx);
                const QPoint globalPos = _voiceChatListView->viewport()->mapToGlobal(
                    vr.isValid() ? vr.center() : _voiceChatListView->viewport()->rect().center());
                ChannelContextMenus::popupMessageMoreMenu(
                    this,
                    globalPos,
                    _guildId,
                    _voiceChannelId,
                    msg->messageId,
                    msg->content,
                    msg->pinned,
                    msg->senderUserId,
                    _guildCatalog,
                    _channelChat);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void VoiceStageWorkspaceWidget::layoutFloatingStageAnchors() {
    if (!_stageCenterCol) return;
    const int stageW = _stageCenterCol->width();
    const int stageH = _stageCenterCol->height();

    if (_backToTextPillBtn && _backToTextPillBtn->isVisible()) {
        const int bw = std::clamp(_backToTextPillBtn->sizeHint().width() + 18, 108, 220);
        _backToTextPillBtn->setGeometry(16, stageH - 44, bw, 32);
        _backToTextPillBtn->raise();
    }

    if (_allMembersDrawerBtn) {
        const int hw = std::clamp(_allMembersDrawerBtn->sizeHint().width() + 22, 128, 190);
        _allMembersDrawerBtn->setGeometry((stageW - hw) / 2, stageH - 44, hw, 32);
        _allMembersDrawerBtn->raise();
    }

    if (_allMembersDrawerFrame && _allMembersDrawerFrame->isVisible()) {
        const int dw = std::clamp(stageW - 64, 280, 620);
        const int dh = 104;
        _allMembersDrawerFrame->setGeometry((stageW - dw) / 2, stageH - 52 - dh, dw, dh);
        _allMembersDrawerFrame->raise();
    }

    syncVideoCanvasGeometryAndTiles();
}

void VoiceStageWorkspaceWidget::resizeEvent(QResizeEvent *event) {
    QWidget::resizeEvent(event);
    layoutFloatingStageAnchors();
}

void VoiceStageWorkspaceWidget::hideEvent(QHideEvent *event) {
    // Fully retire DX11 VideoCanvas / VideoRenderSession and unsubscribe remote video
    // while stage workspace is hidden (e.g. user switched to Fig.1 text channel or Friends)
    teardownVideoPipeline();
    submitHiddenViewportIntent();
    QWidget::hideEvent(event);
}

void VoiceStageWorkspaceWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if (_voiceChatVisible) {
        _voiceChatHasUnread = false;
        markVoiceChatReadIfVisible();
        updateChatToggleButtonIcon();
    }
    syncStageState(_lastSpeakingUserIds, _lastLocallyMutedUserIds);
    layoutFloatingStageAnchors();
}

void VoiceStageWorkspaceWidget::refreshTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = devicePixelRatioF();

    _stageCenterCol->setStyleSheet(QStringLiteral(
        "QWidget#channelVoiceStageCenterCol { background: %1; }")
        .arg(ChannelUi::qss(pal.stageBg)));
    if (auto *topBar = _stageCenterCol->findChild<QWidget *>(QStringLiteral("channelVoiceStageTopBar"))) {
        topBar->setStyleSheet(QStringLiteral(
            "QWidget#channelVoiceStageTopBar { background: transparent; border-bottom: 1px solid %1; }")
            .arg(ChannelUi::qss(pal.borderSubtle)));
    }

    const bool inVoice = _voiceSession && _voiceSession->isInVoiceChannel();
    _stageSpeakerIconLabel->setPixmap(
        _icons.pixmap(ChannelUi::Glyph::Speaker, 16, inVoice ? pal.success : pal.lime, dpr));
    _stageTitleLabel->setStyleSheet(
        QStringLiteral("color: %1; background: transparent;").arg(pal.textPrimary.name()));

    auto styleModePill = [&](QPushButton *btn, bool active) {
        if (!btn) return;
        btn->setFont(ChannelUi::pixelFont(12, active ? QFont::Bold : QFont::Medium));
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 6px; padding: 0 10px; outline: none; }"
            "QPushButton:hover { color: %3; background: %4; }"
            "QPushButton:pressed { background: %5; }")
            .arg(active ? ChannelUi::qss(pal.lime) : QStringLiteral("transparent"),
                 active ? pal.limeInk.name() : pal.textSecondary.name(),
                 active ? pal.limeInk.name() : pal.textPrimary.name(),
                 active ? ChannelUi::qss(pal.limeHover) : ChannelUi::qss(pal.hoverBg),
                 active ? ChannelUi::qss(pal.lime.darker(112)) : ChannelUi::qss(pal.selectedBg)));
    };
    if (auto *wrap = _stageCenterCol->findChild<QWidget *>(QStringLiteral("channelStageModeCapsuleWrap"))) {
        wrap->setStyleSheet(QStringLiteral(
            "QWidget#channelStageModeCapsuleWrap { background: %1; "
            "border: 1px solid %2; border-radius: 8px; }")
            .arg(ChannelUi::qss(pal.cardAltBg), ChannelUi::qss(pal.borderSubtle)));
    }
    styleModePill(_modeFreeBtn, _layoutMode == VoiceStageLayoutMode::FreeMode);
    styleModePill(_modeFocusBtn, _layoutMode == VoiceStageLayoutMode::ShareFocus);
    styleModePill(_modeGridBtn, _layoutMode == VoiceStageLayoutMode::GridView);

    const bool localSharing = _voiceSession && _voiceSession->isScreenSharing();
    auto styleCircleBtn = [&](QPushButton *btn, ChannelUi::Glyph glyph, bool active) {
        if (!btn) return;
        btn->setIcon(QIcon(_icons.pixmap(glyph, 14, active ? pal.limeInk : pal.textSecondary, dpr)));
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; border: 1px solid %2; border-radius: 15px; outline: none; }"
            "QPushButton:hover { background: %3; }"
            "QPushButton:pressed { background: %4; }")
            .arg(active ? ChannelUi::qss(pal.lime) : ChannelUi::qss(pal.cardBg),
                 active ? ChannelUi::qss(pal.lime) : ChannelUi::qss(pal.border),
                 active ? ChannelUi::qss(pal.limeHover) : ChannelUi::qss(pal.hoverBg),
                 active ? ChannelUi::qss(pal.lime.darker(112)) : ChannelUi::qss(pal.selectedBg)));
    };
    styleCircleBtn(_topShareBtn, ChannelUi::Glyph::ScreenShare, localSharing);
    styleCircleBtn(_topChatToggleBtn, ChannelUi::Glyph::ChatBubble, _voiceChatVisible);
    updateChatToggleButtonIcon();

    // HUD overlay bar styling
    _hudOverlayBar->setStyleSheet(QStringLiteral(
        "background: %1; border-top-left-radius: 10px; border-top-right-radius: 10px; "
        "border: 1px solid %2; border-bottom: none;")
        .arg(ChannelUi::qss(pal.cardBg), ChannelUi::qss(pal.border)));
    _hudLiveBadge->setStyleSheet(QStringLiteral(
        "background: %1; color: #FFFFFF; border-radius: 4px;").arg(pal.danger.name()));
    _hudStreamTitleLabel->setStyleSheet(
        QStringLiteral("color: %1; background: transparent; border: none;").arg(pal.textPrimary.name()));
    _hudProcessAudioTag->setStyleSheet(QStringLiteral(
        "background: %1; color: %2; border-radius: 4px; border: none;")
        .arg(ChannelUi::qss(Style::withOpacity(pal.success, 0.16)), pal.success.name()));
    _hudQualityTag->setStyleSheet(QStringLiteral(
        "background: %1; color: %2; border-radius: 4px; border: none;")
        .arg(ChannelUi::qss(pal.cardAltBg), pal.textSecondary.name()));
    _hudStreamVolumeValLabel->setStyleSheet(
        QStringLiteral("color: %1; background: transparent; border: none;").arg(pal.textSecondary.name()));
    if (_hudStopWatchingBtn) {
        _hudStopWatchingBtn->setFont(ChannelUi::pixelFont(11, QFont::DemiBold));
        _hudStopWatchingBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 0 10px; outline: none; }"
            "QPushButton:hover { background: %4; color: %5; border-color: %6; }"
            "QPushButton:pressed { background: %7; }")
            .arg(ChannelUi::qss(pal.cardAltBg),
                 pal.textSecondary.name(),
                 ChannelUi::qss(pal.border),
                 ChannelUi::qss(pal.dangerSoft),
                 pal.danger.name(),
                 pal.danger.name(),
                 ChannelUi::qss(Style::withOpacity(pal.danger, 0.28))));
    }

    // Floating bottom anchor pills
    const QString floatingPillQss = QStringLiteral(
        "QPushButton { background: %1; color: %2; "
        "border: 1px solid %3; border-radius: 16px; padding: 0 14px; outline: none; }"
        "QPushButton:hover { background: %4; border-color: %5; }"
        "QPushButton:pressed { background: %6; border-color: %5; }")
        .arg(ChannelUi::qss(pal.cardBg),
             pal.textPrimary.name(),
             ChannelUi::qss(pal.border),
             ChannelUi::qss(pal.hoverBg),
             pal.lime.name(),
             ChannelUi::qss(pal.selectedBg));
    _backToTextPillBtn->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    _backToTextPillBtn->setStyleSheet(floatingPillQss);
    _allMembersDrawerBtn->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    _allMembersDrawerBtn->setStyleSheet(floatingPillQss);

    _allMembersDrawerFrame->setStyleSheet(QStringLiteral(
        "QFrame#channelStageAllMembersDrawer { background: %1; "
        "border: 1px solid %2; border-radius: 14px; }")
        .arg(ChannelUi::qss(pal.cardBg), ChannelUi::qss(pal.border)));

    // Right 316px voice chat column
    _voiceChatCol->setStyleSheet(QStringLiteral(
        "QWidget#channelVoiceStageChatCol { background: %1; border-left: 1px solid %2; }")
        .arg(ChannelUi::qss(pal.sidebarBg), ChannelUi::qss(pal.borderSubtle)));
    _voiceChatTitleLabel->setStyleSheet(
        QStringLiteral("color: %1; background: transparent;").arg(pal.textPrimary.name()));
    _voiceChatCloseBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::CloseCross, 13, pal.textSecondary, dpr)));
    _voiceChatHintLabel->setStyleSheet(QStringLiteral(
        "background: %1; color: %2; border-bottom: 1px solid %3;")
        .arg(ChannelUi::qss(pal.cardAltBg), pal.textMuted.name(), ChannelUi::qss(pal.borderSubtle)));

    if (_voiceChatComposer) _voiceChatComposer->refreshTheme();
    if (_pureVoiceHero) _pureVoiceHero->refreshTheme();
    if (_tileListView) _tileListView->viewport()->update();
    if (_drawerListView) _drawerListView->viewport()->update();
    if (_voiceChatListView) _voiceChatListView->viewport()->update();
    update();
}

void VoiceStageWorkspaceWidget::retranslateUi() {
    setAccessibleName(QCoreApplication::translate("MeetingUI", "Voice Channel and Screen Share Stage Workspace"));
    _modeFreeBtn->setText(QCoreApplication::translate("MeetingUI", "Free Mode"));
    _modeFreeBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Free Mode"));
    _modeFocusBtn->setText(QCoreApplication::translate("MeetingUI", "Share Focus"));
    _modeFocusBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Share Focus Mode"));
    _modeGridBtn->setText(QCoreApplication::translate("MeetingUI", "Grid View"));
    _modeGridBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Grid View Mode"));

    _topShareBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Start or Stop Screen Share"));
    _topShareBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Screen Share Quick Button"));
    _topChatToggleBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Show or Hide Voice Channel Text Chat"));
    _topChatToggleBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Toggle Voice Channel Chat"));

    _hudProcessAudioTag->setText(QCoreApplication::translate("MeetingUI", "App Audio"));
    _hudStreamVolumeSlider->setAccessibleName(QCoreApplication::translate("MeetingUI", "Stream Receive Volume"));
    if (_hudStopWatchingBtn) {
        const QString stopText = QCoreApplication::translate("MeetingUI", "Stop Watching");
        _hudStopWatchingBtn->setText(stopText);
        _hudStopWatchingBtn->setAccessibleName(stopText);
        _hudStopWatchingBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Exit stream view and return to pure voice"));
    }

    _tileListView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Voice Stage Member Cards"));
    _drawerListView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Voice Channel All Members Drawer"));

    _backToTextPillBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Return to last viewed text channel (stays connected to voice)"));
    _backToTextPillBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Return to Last Viewed Text Channel"));

    const QString arrow = _allMembersDrawerVisible ? QStringLiteral("▼") : QStringLiteral("▲");
    _allMembersDrawerBtn->setText(
        QCoreApplication::translate("MeetingUI", "%1 All Members (%2)").arg(arrow).arg(_tileModel->rowCount()));
    _allMembersDrawerBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Toggle All Active Voice Members Drawer"));

    _voiceChatCloseBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Collapse Voice Channel Chat"));
    _voiceChatCloseBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Close Voice Channel Chat"));
    _voiceChatHintLabel->setText(
        QCoreApplication::translate("MeetingUI", "Dedicated real-time chat for this voice channel — share links without interrupting voice."));
    _voiceChatListView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Voice Channel Chat Messages"));
    if (_pureVoiceHero) _pureVoiceHero->retranslateUi();
    if (_voiceChatComposer) _voiceChatComposer->retranslateUi();
}

} // namespace MeetingUI
