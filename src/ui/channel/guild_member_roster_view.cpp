// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/guild_member_roster_view.h"

#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QHash>
#include <QtGui/QFontMetrics>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {

// ---------------------------------------------------------------------------
// GuildMemberRosterModel
// ---------------------------------------------------------------------------

GuildMemberRosterModel::GuildMemberRosterModel(QObject *parent)
    : QAbstractListModel(parent) {}

int GuildMemberRosterModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(_entries.size());
}

Qt::ItemFlags GuildMemberRosterModel::flags(const QModelIndex &index) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_entries.size())) {
        return Qt::NoItemFlags;
    }
    if (_entries[static_cast<size_t>(index.row())].isSectionHeader) {
        return Qt::NoItemFlags;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

QVariant GuildMemberRosterModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_entries.size())) {
        return {};
    }
    const auto &e = _entries[static_cast<size_t>(index.row())];
    if (e.isSectionHeader) {
        switch (role) {
        case Qt::DisplayRole:
        case Qt::AccessibleTextRole:
        case RosterSectionTitleRole:
            return e.sectionTitle;
        case RosterIsSectionHeaderRole:
            return true;
        default:
            return {};
        }
    }

    const auto &m = e.member;
    switch (role) {
    case Qt::DisplayRole:
    case Qt::AccessibleTextRole:
    case RosterDisplayNameRole:
        return m.displayName();
    case RosterIsSectionHeaderRole:
        return false;
    case RosterUserIdRole:
        return m.userId;
    case RosterAvatarUrlRole:
        return m.avatarUrl;
    case RosterSignatureRole:
        return m.signature;
    case RosterIsOwnerRole:
        return m.isOwner;
    case RosterRoleNameRole:
        return m.highestRoleName;
    case RosterRoleColorRole:
        return m.highestRoleColor;
    case RosterOnlineRole:
        return m.online;
    case RosterPresenceStatusRole:
        return m.presenceStatus;
    case RosterActiveVoiceChannelIdRole:
        return m.activeChannelId;
    case RosterActiveVoiceChannelNameRole:
        return m.activeChannelName;
    case RosterScreenSharingRole:
        return m.screenSharing;
    case RosterSelfMutedRole:
        return m.selfMuted;
    case RosterSelfDeafenedRole:
        return m.selfDeafened;
    case RosterLocallyMutedRole:
        return e.locallyMuted;
    case RosterSpeakingRole:
        return e.speaking;
    default:
        return {};
    }
}

void GuildMemberRosterModel::setMembers(
        const std::vector<OpenMeeting::GuildMember> &members,
        const OpenMeeting::GuildSnapshot *guildSnapshot,
        const QSet<QString> &speakingUserIds,
        const QSet<QString> &locallyMutedUserIds) {
    // Overlay real-time voice states from guildSnapshot so activeChannelName,
    // screenSharing, selfMuted, and selfDeafened stay live between member list refreshes
    QHash<QString, OpenMeeting::VoiceMemberState> liveVoice;
    QHash<QString, QString> channelNames;
    if (guildSnapshot) {
        for (const auto &ch : guildSnapshot->channels) {
            channelNames.insert(ch.channelId, ch.name);
        }
        for (const auto &vs : guildSnapshot->voiceStates) {
            liveVoice.insert(vs.userId, vs);
        }
    }

    std::vector<OpenMeeting::GuildMember> enriched = members;
    QSet<QString> seenUsers;
    const QString ownerUid = guildSnapshot ? guildSnapshot->ownerUserId : QString();
    for (auto &m : enriched) {
        seenUsers.insert(m.userId);
        if (!ownerUid.isEmpty() && m.userId == ownerUid) {
            m.isOwner = true;
        }
        if (!m.avatarUrl.trimmed().isEmpty()) {
            InitialsAvatarPainter::setUserAvatarUrl(m.userId, m.avatarUrl);
        }
        const auto vit = liveVoice.constFind(m.userId);
        if (vit != liveVoice.cend()) {
            m.online = true;
            m.activeChannelId = vit->channelId;
            m.activeChannelName = channelNames.value(vit->channelId, m.activeChannelName);
            m.screenSharing = vit->screenSharing;
            m.selfMuted = vit->selfMuted || vit->serverMuted;
            m.selfDeafened = vit->selfDeafened;
        }
    }
    // Include any active voice member not yet in cached directory
    if (guildSnapshot) {
        for (const auto &vs : guildSnapshot->voiceStates) {
            if (!seenUsers.contains(vs.userId)) {
                OpenMeeting::GuildMember synth;
                synth.userId = vs.userId;
                synth.nickname = vs.displayName();
                synth.isOwner = (!ownerUid.isEmpty() && vs.userId == ownerUid);
                synth.online = true;
                synth.activeChannelId = vs.channelId;
                synth.activeChannelName = channelNames.value(vs.channelId);
                synth.screenSharing = vs.screenSharing;
                synth.selfMuted = vs.selfMuted || vs.serverMuted;
                synth.selfDeafened = vs.selfDeafened;
                enriched.push_back(std::move(synth));
            }
        }
    }

    std::vector<OpenMeeting::GuildMember> onlineList;
    std::vector<OpenMeeting::GuildMember> offlineList;
    for (const auto &m : enriched) {
        if (m.online) onlineList.push_back(m);
        else offlineList.push_back(m);
    }

    auto sortFn = [](const OpenMeeting::GuildMember &a, const OpenMeeting::GuildMember &b) {
        const bool aInVoice = !a.activeChannelId.isEmpty();
        const bool bInVoice = !b.activeChannelId.isEmpty();
        if (aInVoice != bInVoice) return aInVoice;
        if (a.isOwner != b.isOwner) return a.isOwner;
        return a.displayName().localeAwareCompare(b.displayName()) < 0;
    };
    std::sort(onlineList.begin(), onlineList.end(), sortFn);
    std::sort(offlineList.begin(), offlineList.end(), sortFn);

    std::vector<Entry> next;
    next.reserve(onlineList.size() + offlineList.size() + 2);

    {
        Entry head;
        head.isSectionHeader = true;
        head.sectionTitle = QCoreApplication::translate("MeetingUI", "Online - %1")
            .arg(onlineList.size());
        next.push_back(std::move(head));
    }
    for (auto &m : onlineList) {
        Entry e;
        e.speaking = speakingUserIds.contains(m.userId);
        e.locallyMuted = locallyMutedUserIds.contains(m.userId);
        e.member = std::move(m);
        next.push_back(std::move(e));
    }

    if (!offlineList.empty()) {
        Entry head;
        head.isSectionHeader = true;
        head.sectionTitle = QCoreApplication::translate("MeetingUI", "Offline - %1")
            .arg(offlineList.size());
        next.push_back(std::move(head));
        for (auto &m : offlineList) {
            Entry e;
            e.locallyMuted = locallyMutedUserIds.contains(m.userId);
            e.member = std::move(m);
            next.push_back(std::move(e));
        }
    }

    if (next == _entries) {
        return;
    }
    if (next.size() == _entries.size()) {
        _entries = std::move(next);
        if (!_entries.empty()) {
            emit dataChanged(index(0, 0), index(static_cast<int>(_entries.size()) - 1, 0));
        }
        return;
    }
    if (next.size() > _entries.size()) {
        const int oldCnt = static_cast<int>(_entries.size());
        const int newCnt = static_cast<int>(next.size());
        beginInsertRows(QModelIndex(), oldCnt, newCnt - 1);
        _entries = std::move(next);
        endInsertRows();
        if (oldCnt > 0) {
            emit dataChanged(index(0, 0), index(oldCnt - 1, 0));
        }
        return;
    }
    const int oldCnt = static_cast<int>(_entries.size());
    const int newCnt = static_cast<int>(next.size());
    beginRemoveRows(QModelIndex(), newCnt, oldCnt - 1);
    _entries = std::move(next);
    endRemoveRows();
    if (newCnt > 0) {
        emit dataChanged(index(0, 0), index(newCnt - 1, 0));
    }
}

// ---------------------------------------------------------------------------
// GuildMemberRosterDelegate
// ---------------------------------------------------------------------------

GuildMemberRosterDelegate::GuildMemberRosterDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {}

QSize GuildMemberRosterDelegate::sizeHint(
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    if (index.data(RosterIsSectionHeaderRole).toBool()) {
        return QSize(option.rect.width(), 28);
    }
    return QSize(option.rect.width(), 44);
}

void GuildMemberRosterDelegate::paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    if (!painter || !index.isValid()) {
        return;
    }
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    if (index.data(RosterIsSectionHeaderRole).toBool()) {
        painter->setFont(ChannelUi::pixelFont(11, QFont::DemiBold));
        painter->setPen(pal.textMuted);
        painter->drawText(
            option.rect.adjusted(14, 4, -10, 0),
            Qt::AlignVCenter | Qt::AlignLeft,
            index.data(RosterSectionTitleRole).toString());
        painter->restore();
        return;
    }

    const QRect card = option.rect.adjusted(8, 1, -8, -1);
    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;
    const bool hasFocus = (option.state & QStyle::State_HasFocus) != 0;
    const bool online = index.data(RosterOnlineRole).toBool();

    if (hovered) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(pal.hoverBg);
        painter->drawRoundedRect(QRectF(card), 7.0, 7.0);
    }
    if (hasFocus) {
        Style::Primitives::drawFocusRing(*painter, QRectF(card), 7.0, pal.lime);
    }

    const QString userId = index.data(RosterUserIdRole).toString();
    const QString name = index.data(RosterDisplayNameRole).toString();
    const QString signature = index.data(RosterSignatureRole).toString().trimmed();
    const bool isOwner = index.data(RosterIsOwnerRole).toBool();
    const bool speaking = index.data(RosterSpeakingRole).toBool();
    const QString presenceWire = index.data(RosterPresenceStatusRole).toString();
    const auto presence = online
        ? (presenceWire == QStringLiteral("away")
            ? OpenMeeting::PresenceStatus::Away
            : OpenMeeting::PresenceStatus::Online)
        : OpenMeeting::PresenceStatus::Offline;

    const QRectF avatarRect(card.left() + 6.0, card.center().y() - 16.0, 32.0, 32.0);
    painter->save();
    if (!online) {
        painter->setOpacity(0.42);
    }
    if (online && speaking) {
        painter->setPen(QPen(pal.lime, 1.8));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(avatarRect.adjusted(-1.5, -1.5, 1.5, 1.5));
    }
    InitialsAvatarPainter::paintAvatar(
        *painter,
        avatarRect,
        userId.isEmpty() ? name : userId,
        name,
        online ? std::optional<OpenMeeting::PresenceStatus>(presence) : std::nullopt,
        hovered ? pal.hoverBg : pal.sidebarBg,
        /*grayscale=*/!online);
    painter->restore();

    int rightEdge = card.right() - 6;
    const QString activeVcName = index.data(RosterActiveVoiceChannelNameRole).toString();
    const QString activeVcId = index.data(RosterActiveVoiceChannelIdRole).toString();
    const bool inVoice = online && !activeVcId.isEmpty();
    const bool streaming = online && index.data(RosterScreenSharingRole).toBool();
    const bool selfMuted = index.data(RosterSelfMutedRole).toBool();
    const bool selfDeafened = index.data(RosterSelfDeafenedRole).toBool();

    // Owner crown badge on right (Fig.1: bright gold when online, dimmed gold when offline)
    if (isOwner) {
        painter->save();
        if (!online) {
            painter->setOpacity(0.50);
        }
        const QColor crownColor = pal.dark ? QColor(0xE8, 0xB8, 0x4B) : QColor(0xD9, 0x9B, 0x26);
        const QPixmap &crownPix = _icons.pixmap(ChannelUi::Glyph::Crown, 14, crownColor, dpr);
        painter->drawPixmap(rightEdge - 14, card.center().y() - 7, crownPix);
        painter->restore();
        rightEdge -= 19;
    }

    // Side-by-side dual audio status icons when in voice and muted/deafened!
    if (inVoice) {
        const int audioW = ChannelUi::paintDualAudioStatusIcons(
            *painter,
            _icons,
            rightEdge,
            card.center().y(),
            12,
            selfMuted || selfDeafened,
            selfDeafened,
            pal.danger,
            dpr);
        if (audioW > 0) {
            rightEdge -= (audioW + 5);
        }
    }

    if (streaming) {
        const int sw = ChannelUi::paintPillBadge(
            *painter,
            rightEdge,
            card.center().y(),
            QCoreApplication::translate("MeetingUI", "Live"),
            pal.danger,
            Qt::white,
            15,
            10);
        rightEdge -= (sw + 5);
    }

    const int textLeft = qRound(avatarRect.right() + 9.0);
    const int availW = std::max(0, rightEdge - textLeft);

    const QColor roleColor = ChannelUi::parseHexColor(
        index.data(RosterRoleColorRole).toString(),
        pal.textPrimary);

    if (inVoice) {
        // Two-line online-in-voice layout: Name on line 1, Vector speaker glyph + Voice Channel name on line 2
        painter->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
        painter->setPen(roleColor);
        const QFontMetrics nfm(painter->font());
        painter->drawText(
            QRect(textLeft, card.top() + 5, availW, 16),
            Qt::AlignVCenter | Qt::AlignLeft,
            nfm.elidedText(name, Qt::ElideRight, availW));

        const QPixmap &spkPix = _icons.pixmap(ChannelUi::Glyph::Speaker, 11, pal.lime, dpr);
        painter->drawPixmap(textLeft, card.top() + 24, spkPix);

        painter->setFont(ChannelUi::pixelFont(11, QFont::Normal));
        painter->setPen(pal.lime);
        const QFontMetrics sfm(painter->font());
        const QString sub = activeVcName.isEmpty()
            ? QCoreApplication::translate("MeetingUI", "In Voice Channel")
            : activeVcName;
        const int subLeft = textLeft + 14;
        const int subW = std::max(0, rightEdge - subLeft);
        painter->drawText(
            QRect(subLeft, card.top() + 22, subW, 16),
            Qt::AlignVCenter | Qt::AlignLeft,
            sfm.elidedText(sub, Qt::ElideRight, subW));
    } else if (online && !signature.isEmpty()) {
        // Fig.1: Online member with custom activity/bio subtitle
        painter->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
        painter->setPen(roleColor);
        const QFontMetrics nfm(painter->font());
        painter->drawText(
            QRect(textLeft, card.top() + 5, availW, 16),
            Qt::AlignVCenter | Qt::AlignLeft,
            nfm.elidedText(name, Qt::ElideRight, availW));

        painter->setFont(ChannelUi::pixelFont(11, QFont::Normal));
        painter->setPen(pal.textSecondary);
        const QFontMetrics sfm(painter->font());
        painter->drawText(
            QRect(textLeft, card.top() + 22, availW, 16),
            Qt::AlignVCenter | Qt::AlignLeft,
            sfm.elidedText(signature, Qt::ElideRight, availW));
    } else {
        painter->save();
        if (!online) {
            painter->setOpacity(0.58);
        }
        painter->setFont(ChannelUi::pixelFont(12, online ? QFont::DemiBold : QFont::Normal));
        painter->setPen(online ? roleColor : pal.textMuted);
        const QFontMetrics nfm(painter->font());
        painter->drawText(
            QRect(textLeft, card.top(), availW, card.height()),
            Qt::AlignVCenter | Qt::AlignLeft,
            nfm.elidedText(name, Qt::ElideRight, availW));
        painter->restore();
    }

    painter->restore();
}

bool GuildMemberRosterDelegate::editorEvent(
        QEvent *event,
        QAbstractItemModel *,
        const QStyleOptionViewItem &,
        const QModelIndex &index) {
    if (!event || !index.isValid() || index.data(RosterIsSectionHeaderRole).toBool()) {
        return false;
    }
    if (event->type() == QEvent::MouseButtonRelease) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton) {
            emit memberContextMenuRequested(
                index.data(RosterUserIdRole).toString(),
                index.data(RosterDisplayNameRole).toString(),
                index.data(RosterActiveVoiceChannelIdRole).toString(),
                ChannelUi::mouseGlobalPos(me));
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// GuildMemberRosterView
// ---------------------------------------------------------------------------

GuildMemberRosterView::GuildMemberRosterView(QWidget *parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("channelGuildMemberRosterView"));
    setFixedWidth(kRosterWidth);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 10, 0, 8);
    root->setSpacing(6);

    _quickTeamInviteBtn = new QPushButton(this);
    _quickTeamInviteBtn->setObjectName(QStringLiteral("channelRosterQuickTeamInviteBtn"));
    _quickTeamInviteBtn->setFixedHeight(48);
    _quickTeamInviteBtn->setCursor(Qt::PointingHandCursor);
    connect(_quickTeamInviteBtn, &QPushButton::clicked,
            this, &GuildMemberRosterView::quickInviteCardClicked);

    auto *cardWrap = new QVBoxLayout();
    cardWrap->setContentsMargins(10, 0, 10, 2);
    cardWrap->addWidget(_quickTeamInviteBtn);
    root->addLayout(cardWrap);

    _listView = new QListView(this);
    _listView->setObjectName(QStringLiteral("channelGuildMemberRosterListView"));
    _listView->setFrameShape(QFrame::NoFrame);
    _listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _listView->setSelectionMode(QAbstractItemView::NoSelection);
    _listView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _listView->setMouseTracking(true);
    _listView->setContextMenuPolicy(Qt::CustomContextMenu);
    _listView->viewport()->setAutoFillBackground(false);

    _model = new GuildMemberRosterModel(_listView);
    _delegate = new GuildMemberRosterDelegate(_listView);
    _listView->setModel(_model);
    _listView->setItemDelegate(_delegate);
    _listView->installEventFilter(this);

    connect(_delegate, &GuildMemberRosterDelegate::memberContextMenuRequested,
            this, &GuildMemberRosterView::memberContextMenuRequested);
    connect(_listView, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const auto [idx, globalPos] = ChannelUi::resolveContextMenuTarget(_listView, pos);
        if (!idx.isValid() || idx.data(RosterIsSectionHeaderRole).toBool()) return;
        emit memberContextMenuRequested(
            idx.data(RosterUserIdRole).toString(),
            idx.data(RosterDisplayNameRole).toString(),
            idx.data(RosterActiveVoiceChannelIdRole).toString(),
            globalPos);
    });

    root->addWidget(_listView, 1);

    InitialsAvatarPainter::registerAvatarChangedCallback(this, [this] {
        if (_listView && _listView->viewport()) {
            _listView->viewport()->update();
        }
    });

    retranslateUi();
    refreshTheme();
}

bool GuildMemberRosterView::eventFilter(QObject *watched, QEvent *event) {
    if (watched == _listView && _listView && event && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        const bool isActivate = !ke->isAutoRepeat() &&
            (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter || ke->key() == Qt::Key_Space);
        const bool isContextKey = !ke->isAutoRepeat() &&
            (ke->key() == Qt::Key_Menu ||
             (ke->key() == Qt::Key_F10 && (ke->modifiers() & Qt::ShiftModifier)));
        if (isActivate || isContextKey) {
            QModelIndex idx = _listView->currentIndex();
            if ((!idx.isValid() || idx.data(RosterIsSectionHeaderRole).toBool()) && _model) {
                for (int r = 0; r < _model->rowCount(); ++r) {
                    const QModelIndex cand = _model->index(r, 0);
                    if (!cand.data(RosterIsSectionHeaderRole).toBool()) {
                        idx = cand;
                        _listView->setCurrentIndex(idx);
                        break;
                    }
                }
            }
            if (idx.isValid() && !idx.data(RosterIsSectionHeaderRole).toBool()) {
                const QRect vr = _listView->visualRect(idx);
                const QPoint globalPos = _listView->viewport()->mapToGlobal(
                    vr.isValid() ? vr.center() : _listView->viewport()->rect().center());
                emit memberContextMenuRequested(
                    idx.data(RosterUserIdRole).toString(),
                    idx.data(RosterDisplayNameRole).toString(),
                    idx.data(RosterActiveVoiceChannelIdRole).toString(),
                    globalPos);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void GuildMemberRosterView::refreshTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = devicePixelRatioF();

    if (_quickTeamInviteBtn) {
        _quickTeamInviteBtn->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
        _quickTeamInviteBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::UserPlus, 16, pal.lime, dpr)));
        _quickTeamInviteBtn->setIconSize(QSize(16, 16));
        _quickTeamInviteBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 9px; padding: 0 10px; text-align: left; outline: none; }"
            "QPushButton:hover { background: %4; border-color: %5; }"
            "QPushButton:pressed { background: %6; border-color: %5; }")
            .arg(ChannelUi::qss(pal.cardBg),
                 pal.textPrimary.name(),
                 ChannelUi::qss(pal.borderSubtle),
                 ChannelUi::qss(pal.hoverBg),
                 pal.lime.name(),
                 ChannelUi::qss(pal.selectedBg)));
    }
    if (_listView && _listView->viewport()) {
        _listView->viewport()->update();
    }
    update();
}

void GuildMemberRosterView::retranslateUi() {
    setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Online and Offline Member Roster"));
    if (_quickTeamInviteBtn) {
        _quickTeamInviteBtn->setText(QCoreApplication::translate("MeetingUI", " Invite Friends / Squad Up  ›"));
        _quickTeamInviteBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Invite Friends to Join Server"));
    }
    if (_listView) {
        _listView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Server Members List"));
    }
}

void GuildMemberRosterView::paintEvent(QPaintEvent *) {
    QPainter p(this);
    const auto pal = ChannelUi::resolvePalette();
    p.fillRect(rect(), pal.sidebarBg);
    p.setPen(pal.borderSubtle);
    p.drawLine(0, 0, 0, height());
}

} // namespace MeetingUI
