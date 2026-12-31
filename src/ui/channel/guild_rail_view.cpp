// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/guild_rail_view.h"

#include "src/core/guild/dnd_schedule_policy.h"
#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {

// ---------------------------------------------------------------------------
// GuildRailModel
// ---------------------------------------------------------------------------

GuildRailModel::GuildRailModel(QObject *parent)
    : QAbstractListModel(parent) {}

int GuildRailModel::rowCount(const QModelIndex &parent) const {
    if (parent.isValid()) {
        return 0;
    }
    // Row 0: Friends, Row 1: Divider, Rows 2..N+1: Guilds, Last Row: AddGuild
    return static_cast<int>(_guilds.size()) + 3;
}

Qt::ItemFlags GuildRailModel::flags(const QModelIndex &index) const {
    if (!index.isValid()) {
        return Qt::NoItemFlags;
    }
    if (index.row() == 1) {
        // 1px horizontal divider: non-selectable, non-clickable
        return Qt::NoItemFlags;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

QVariant GuildRailModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) {
        return {};
    }
    const int row = index.row();
    const int addRow = static_cast<int>(_guilds.size()) + 2;

    if (row == 0) {
        switch (role) {
        case Qt::DisplayRole:
        case Qt::AccessibleTextRole:
            return QCoreApplication::translate("MeetingUI", "Direct Messages & Friends");
        case Qt::ToolTipRole:
            return QCoreApplication::translate("MeetingUI", "Direct Messages");
        case RailRowKindRole:
            return static_cast<int>(GuildRailRowKind::FriendsEntry);
        case RailUnreadCountRole:
            return _friendsBadgeCount;
        case RailIsActiveRole:
            return _friendsActive;
        default:
            return {};
        }
    }

    if (row == 1) {
        if (role == RailRowKindRole) {
            return static_cast<int>(GuildRailRowKind::Divider);
        }
        return {};
    }

    if (row == addRow) {
        switch (role) {
        case Qt::DisplayRole:
        case Qt::AccessibleTextRole:
        case Qt::ToolTipRole:
            return QCoreApplication::translate("MeetingUI", "Create or Join Server");
        case RailRowKindRole:
            return static_cast<int>(GuildRailRowKind::AddGuild);
        default:
            return {};
        }
    }

    const int guildIdx = row - 2;
    if (guildIdx < 0 || guildIdx >= static_cast<int>(_guilds.size())) {
        return {};
    }
    const auto &g = _guilds[static_cast<size_t>(guildIdx)];
    const bool active = !_friendsActive && !_selectedGuildId.isEmpty() && g.guildId == _selectedGuildId;
    const bool hasVoice = !_activeVoiceGuildId.isEmpty() && g.guildId == _activeVoiceGuildId;

    switch (role) {
    case Qt::DisplayRole:
    case Qt::AccessibleTextRole:
    case RailNameRole:
        return g.name;
    case Qt::ToolTipRole:
        return g.muted
            ? QCoreApplication::translate("MeetingUI", "%1 (Do Not Disturb)").arg(g.name)
            : g.name;
    case RailRowKindRole:
        return static_cast<int>(GuildRailRowKind::Guild);
    case RailGuildIdRole:
        return g.guildId;
    case RailIconTextRole:
        return g.iconText;
    case RailIconColorRole:
        return g.iconColor;
    case RailIconUrlRole:
        return g.iconUrl;
    case RailUnreadCountRole:
        return g.unreadCount;
    case RailIsActiveRole:
        return active;
    case RailIsMutedRole:
        return g.muted;
    case RailHasActiveVoiceRole:
        return hasVoice;
    default:
        return {};
    }
}

void GuildRailModel::setFriendsState(bool friendsActive, int aggregatedUnreadAndRequests) {
    const int clamped = std::max(0, aggregatedUnreadAndRequests);
    const bool activeChanged = (_friendsActive != friendsActive);
    const bool badgeChanged = (_friendsBadgeCount != clamped);
    if (!activeChanged && !badgeChanged) {
        return;
    }
    _friendsActive = friendsActive;
    _friendsBadgeCount = clamped;
    emit dataChanged(index(0, 0), index(0, 0));
    if (activeChanged && !_guilds.empty()) {
        emit dataChanged(index(2, 0), index(static_cast<int>(_guilds.size()) + 1, 0), {RailIsActiveRole});
    }
}

void GuildRailModel::setGuilds(
        const std::vector<OpenMeeting::GuildSnapshot> &guilds,
        const QString &selectedGuildId,
        bool friendsActive,
        const QString &activeVoiceGuildId,
        qint64 nowMs) {
    std::vector<GuildEntry> next;
    next.reserve(guilds.size());
    for (const auto &g : guilds) {
        GuildEntry e;
        e.guildId = g.guildId;
        e.name = g.name;
        e.iconText = g.iconText.trimmed().isEmpty()
            ? InitialsAvatarPainter::extractInitial(g.name)
            : g.iconText.trimmed().left(2);
        e.iconColor = g.iconColor;
        e.iconUrl = g.iconUrl;
        InitialsAvatarPainter::setUserAvatarUrl(
            QStringLiteral("guild:%1").arg(g.guildId), g.iconUrl);
        e.unreadCount = std::max(0, g.unreadCount);
        e.muted = cohavora::guild::IsDndMutedAt(g.muteUntilMs, nowMs);
        next.push_back(std::move(e));
    }

    _selectedGuildId = selectedGuildId;
    _friendsActive = friendsActive;
    _activeVoiceGuildId = activeVoiceGuildId;

    if (next.size() == _guilds.size()) {
        _guilds = std::move(next);
        if (rowCount() > 0) {
            emit dataChanged(index(0, 0), index(rowCount() - 1, 0));
        }
        return;
    }

    if (next.size() > _guilds.size()) {
        const int oldSize = static_cast<int>(_guilds.size());
        const int added = static_cast<int>(next.size()) - oldSize;
        beginInsertRows(QModelIndex(), 2 + oldSize, 2 + oldSize + added - 1);
        _guilds = std::move(next);
        endInsertRows();
        emit dataChanged(index(0, 0), index(rowCount() - 1, 0));
        return;
    }

    const int nextSize = static_cast<int>(next.size());
    const int oldSize = static_cast<int>(_guilds.size());
    beginRemoveRows(QModelIndex(), 2 + nextSize, 2 + oldSize - 1);
    _guilds = std::move(next);
    endRemoveRows();
    if (rowCount() > 0) {
        emit dataChanged(index(0, 0), index(rowCount() - 1, 0));
    }
}

void GuildRailModel::setActiveSelection(bool friendsActive, const QString &selectedGuildId) {
    if (_friendsActive == friendsActive && _selectedGuildId == selectedGuildId) {
        return;
    }
    _friendsActive = friendsActive;
    _selectedGuildId = selectedGuildId;
    if (rowCount() > 0) {
        emit dataChanged(index(0, 0), index(rowCount() - 1, 0), {RailIsActiveRole});
    }
}

void GuildRailModel::setActiveVoiceGuildId(const QString &voiceGuildId) {
    if (_activeVoiceGuildId == voiceGuildId) {
        return;
    }
    _activeVoiceGuildId = voiceGuildId;
    if (!_guilds.empty()) {
        emit dataChanged(index(2, 0), index(static_cast<int>(_guilds.size()) + 1, 0), {RailHasActiveVoiceRole});
    }
}

// ---------------------------------------------------------------------------
// GuildRailDelegate
// ---------------------------------------------------------------------------

GuildRailDelegate::GuildRailDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {}

QSize GuildRailDelegate::sizeHint(const QStyleOptionViewItem &, const QModelIndex &index) const {
    const auto kind = static_cast<GuildRailRowKind>(index.data(RailRowKindRole).toInt());
    if (kind == GuildRailRowKind::Divider) {
        return QSize(GuildRailView::kRailWidth, 13);
    }
    return QSize(GuildRailView::kRailWidth, 50);
}

void GuildRailDelegate::paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    if (!painter || !index.isValid()) {
        return;
    }
    const auto pal = ChannelUi::resolvePalette();
    const auto kind = static_cast<GuildRailRowKind>(index.data(RailRowKindRole).toInt());
    const QRect r = option.rect;
    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    if (kind == GuildRailRowKind::Divider) {
        painter->setPen(QPen(pal.borderSubtle, 1.0));
        const int y = r.center().y();
        painter->drawLine(r.left() + 14, y, r.right() - 14, y);
        painter->restore();
        return;
    }

    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;
    const bool hasFocus = (option.state & QStyle::State_HasFocus) != 0;
    const bool active = index.data(RailIsActiveRole).toBool();
    const QRectF tileRect(
        r.center().x() - 21.0,
        r.center().y() - 21.0,
        42.0,
        42.0);
    const qreal cornerRadius = (active || hovered) ? 13.0 : 16.0;

    // Left active/hover vertical indicator bar
    if (active || (hovered && kind != GuildRailRowKind::AddGuild)) {
        const qreal barH = active ? 24.0 : 12.0;
        const QRectF barRect(r.left() + 1.0, r.center().y() - barH / 2.0, 3.5, barH);
        painter->setPen(Qt::NoPen);
        painter->setBrush(active ? pal.lime : pal.textSecondary);
        painter->drawRoundedRect(barRect, 1.75, 1.75);
    }

    if (kind == GuildRailRowKind::FriendsEntry) {
        painter->setPen(active ? QPen(pal.lime, 1.6) : QPen(pal.borderSubtle, 1.0));
        painter->setBrush(active ? pal.limeSoft : (hovered ? pal.hoverBg : pal.cardBg));
        painter->drawRoundedRect(tileRect, cornerRadius, cornerRadius);

        const QColor iconCol = active ? pal.lime : pal.textPrimary;
        const QPixmap &chatPix = _icons.pixmap(ChannelUi::Glyph::ChatBubble, 20, iconCol, dpr);
        painter->drawPixmap(
            qRound(tileRect.center().x() - 10.0),
            qRound(tileRect.center().y() - 10.0),
            chatPix);

        const int unread = index.data(RailUnreadCountRole).toInt();
        if (unread > 0) {
            const QString badgeText = unread > 99 ? QStringLiteral("99+") : QString::number(unread);
            ChannelUi::paintPillBadge(
                *painter,
                qRound(tileRect.right() + 3.0),
                qRound(tileRect.top() + 5.0),
                badgeText,
                pal.danger,
                Qt::white,
                16,
                10);
        }
        if (hasFocus) {
            Style::Primitives::drawFocusRing(*painter, tileRect.adjusted(-2.0, -2.0, 2.0, 2.0), cornerRadius + 1.0, pal.lime);
        }
        painter->restore();
        return;
    }

    if (kind == GuildRailRowKind::AddGuild) {
        QPen dashPen(hovered ? pal.lime : pal.border, 1.2, hovered ? Qt::SolidLine : Qt::DashLine);
        painter->setPen(dashPen);
        painter->setBrush(hovered ? pal.limeSoft : pal.cardBg);
        painter->drawRoundedRect(tileRect, cornerRadius, cornerRadius);

        const QPixmap &plusPix = _icons.pixmap(
            ChannelUi::Glyph::Plus, 18, hovered ? pal.lime : pal.textSecondary, dpr);
        painter->drawPixmap(
            qRound(tileRect.center().x() - 9.0),
            qRound(tileRect.center().y() - 9.0),
            plusPix);
        if (hasFocus) {
            Style::Primitives::drawFocusRing(*painter, tileRect.adjusted(-2.0, -2.0, 2.0, 2.0), cornerRadius + 1.0, pal.lime);
        }
        painter->restore();
        return;
    }

    // Guild row
    const QString guildId = index.data(RailGuildIdRole).toString();
    const QString iconText = index.data(RailIconTextRole).toString();
    const QColor baseColor = ChannelUi::parseHexColor(
        index.data(RailIconColorRole).toString(),
        InitialsAvatarPainter::colorForUserId(guildId));

    InitialsAvatarPainter::paintRoundedRectIcon(
        *painter,
        tileRect,
        cornerRadius,
        QStringLiteral("guild:%1").arg(guildId),
        iconText,
        baseColor,
        14);
    if (active) {
        painter->setPen(QPen(pal.lime, 1.8));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(tileRect, cornerRadius, cornerRadius);
    }

    const bool muted = index.data(RailIsMutedRole).toBool();
    const int unread = index.data(RailUnreadCountRole).toInt();
    const bool hasVoice = index.data(RailHasActiveVoiceRole).toBool();

    // Top-left slash-bell badge when guild is in DND
    if (muted) {
        const QRectF dndBadge(tileRect.left() - 3.0, tileRect.top() - 3.0, 15.0, 15.0);
        painter->setPen(QPen(pal.railBg, 1.4));
        painter->setBrush(pal.cardAltBg);
        painter->drawEllipse(dndBadge);
        const QPixmap &bellPix = _icons.pixmap(ChannelUi::Glyph::BellOff, 10, pal.textMuted, dpr);
        painter->drawPixmap(qRound(dndBadge.left() + 2.5), qRound(dndBadge.top() + 2.5), bellPix);
    }

    // Top-right unread red badge (suppressed visually when guild DND is active)
    if (unread > 0 && !muted) {
        const QString badgeText = unread > 99 ? QStringLiteral("99+") : QString::number(unread);
        ChannelUi::paintPillBadge(
            *painter,
            qRound(tileRect.right() + 4.0),
            qRound(tileRect.top() + 5.0),
            badgeText,
            pal.danger,
            Qt::white,
            16,
            10);
    }

    // Bottom-right speaker badge when actively connected to a voice channel in this guild
    if (hasVoice) {
        const QRectF voiceBadge(tileRect.right() - 12.0, tileRect.bottom() - 12.0, 16.0, 16.0);
        painter->setPen(QPen(pal.railBg, 1.5));
        painter->setBrush(pal.success);
        painter->drawEllipse(voiceBadge);
        const QPixmap &spkPix = _icons.pixmap(ChannelUi::Glyph::Speaker, 10, Qt::white, dpr);
        painter->drawPixmap(qRound(voiceBadge.left() + 3.0), qRound(voiceBadge.top() + 3.0), spkPix);
    }

    if (hasFocus) {
        Style::Primitives::drawFocusRing(*painter, tileRect.adjusted(-2.0, -2.0, 2.0, 2.0), cornerRadius + 1.0, pal.lime);
    }

    painter->restore();
}

bool GuildRailDelegate::editorEvent(
        QEvent *event,
        QAbstractItemModel *,
        const QStyleOptionViewItem &,
        const QModelIndex &index) {
    if (!event || !index.isValid()) {
        return false;
    }
    const auto kind = static_cast<GuildRailRowKind>(index.data(RailRowKindRole).toInt());
    if (kind == GuildRailRowKind::Divider) {
        return false;
    }
    if (event->type() == QEvent::MouseButtonRelease) {
        auto *me = static_cast<QMouseEvent *>(event);
        if (me->button() == Qt::LeftButton) {
            if (kind == GuildRailRowKind::FriendsEntry) {
                emit friendsClicked();
                return true;
            }
            if (kind == GuildRailRowKind::AddGuild) {
                emit addGuildClicked();
                return true;
            }
            if (kind == GuildRailRowKind::Guild) {
                emit guildClicked(index.data(RailGuildIdRole).toString());
                return true;
            }
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// GuildSelfAvatarButton
// ---------------------------------------------------------------------------

GuildSelfAvatarButton::GuildSelfAvatarButton(QWidget *parent)
    : QPushButton(parent) {
    setObjectName(QStringLiteral("channelRailSelfAvatarButton"));
    setFixedSize(42, 42);
    setCursor(Qt::PointingHandCursor);
    setFlat(true);
    InitialsAvatarPainter::registerAvatarChangedCallback(this, [this] { update(); });
}

void GuildSelfAvatarButton::setUserState(
        const QString &userId,
        const QString &displayName,
        OpenMeeting::PresenceStatus status,
        bool speaking) {
    if (_userId == userId &&
        _displayName == displayName &&
        _status == status &&
        _speaking == speaking) {
        return;
    }
    _userId = userId;
    _displayName = displayName;
    _status = status;
    _speaking = speaking;
    setToolTip(QCoreApplication::translate("MeetingUI", "%1 · Click to switch online status and account menu")
        .arg(displayName.isEmpty() ? QStringLiteral("Cohavora") : displayName));
    update();
}

void GuildSelfAvatarButton::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const auto pal = ChannelUi::resolvePalette();

    const QRectF avatarRect(2.0, 2.0, 38.0, 38.0);
    if (_speaking) {
        p.setPen(QPen(pal.lime, 2.2));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(avatarRect.adjusted(-1.0, -1.0, 1.0, 1.0));
    }

    InitialsAvatarPainter::paintAvatar(
        p,
        avatarRect.adjusted(1.5, 1.5, -1.5, -1.5),
        _userId.isEmpty() ? QStringLiteral("self") : _userId,
        _displayName.isEmpty() ? QStringLiteral("Me") : _displayName,
        _status,
        pal.railBg);
}

// ---------------------------------------------------------------------------
// GuildRailView
// ---------------------------------------------------------------------------

GuildRailView::GuildRailView(QWidget *parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("channelGuildRailView"));
    setFixedWidth(kRailWidth);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 6, 0, 10);
    root->setSpacing(6);

    _listView = new QListView(this);
    _listView->setObjectName(QStringLiteral("channelGuildRailListView"));
    _listView->setFrameShape(QFrame::NoFrame);
    _listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _listView->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _listView->setSelectionMode(QAbstractItemView::SingleSelection);
    _listView->setMouseTracking(true);
    _listView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _listView->setContextMenuPolicy(Qt::CustomContextMenu);
    _listView->viewport()->setAutoFillBackground(false);

    _model = new GuildRailModel(_listView);
    _delegate = new GuildRailDelegate(_listView);
    _listView->setModel(_model);
    _listView->setItemDelegate(_delegate);
    _listView->installEventFilter(this);
    setFocusProxy(_listView);
    InitialsAvatarPainter::registerAvatarChangedCallback(this, [this] {
        if (_listView && _listView->viewport()) {
            _listView->viewport()->update();
        }
    });

    connect(_delegate, &GuildRailDelegate::friendsClicked,
            this, &GuildRailView::friendsSelected);
    connect(_delegate, &GuildRailDelegate::guildClicked,
            this, &GuildRailView::guildSelected);
    connect(_delegate, &GuildRailDelegate::addGuildClicked,
            this, &GuildRailView::createOrJoinGuildRequested);
    connect(_listView, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const auto [idx, globalPos] = ChannelUi::resolveContextMenuTarget(_listView, pos);
        if (!idx.isValid()) return;
        const auto kind = static_cast<GuildRailRowKind>(idx.data(RailRowKindRole).toInt());
        if (kind == GuildRailRowKind::Guild) {
            emit guildContextMenuRequested(idx.data(RailGuildIdRole).toString(), globalPos);
        }
    });

    root->addWidget(_listView, 1);

    auto *bottomSep = new QWidget(this);
    bottomSep->setFixedHeight(1);
    root->addWidget(bottomSep);

    _selfAvatarBtn = new GuildSelfAvatarButton(this);
    connect(_selfAvatarBtn, &QPushButton::clicked, this, [this] {
        const QPoint anchor = _selfAvatarBtn->mapToGlobal(QPoint(_selfAvatarBtn->width() + 6, 0));
        emit selfAccountMenuRequested(anchor);
    });
    root->addWidget(_selfAvatarBtn, 0, Qt::AlignHCenter);

    retranslateUi();
    refreshTheme();
}

void GuildRailView::refreshTheme() {
    if (_listView && _listView->viewport()) {
        _listView->viewport()->update();
    }
    if (_selfAvatarBtn) {
        _selfAvatarBtn->update();
    }
    update();
}

void GuildRailView::retranslateUi() {
    setAccessibleName(QCoreApplication::translate("MeetingUI", "Friends and Servers Navigation Rail"));
    if (_listView) {
        _listView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Friends Entry and Joined Servers List"));
    }
    if (_selfAvatarBtn) {
        _selfAvatarBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Current User Status and Account Menu"));
    }
}

bool GuildRailView::eventFilter(QObject *watched, QEvent *event) {
    if (watched == _listView && event && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (!ke->isAutoRepeat() &&
            (ke->key() == Qt::Key_Menu ||
             (ke->key() == Qt::Key_F10 && (ke->modifiers() & Qt::ShiftModifier)))) {
            const QModelIndex idx = _listView->currentIndex();
            if (idx.isValid() &&
                static_cast<GuildRailRowKind>(idx.data(RailRowKindRole).toInt()) == GuildRailRowKind::Guild) {
                const QRect vr = _listView->visualRect(idx);
                const QPoint globalPos = _listView->viewport()->mapToGlobal(
                    vr.isValid() ? vr.center() : _listView->viewport()->rect().center());
                emit guildContextMenuRequested(idx.data(RailGuildIdRole).toString(), globalPos);
                return true;
            }
        }
        if (!ke->isAutoRepeat() &&
            (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter || ke->key() == Qt::Key_Space)) {
            QModelIndex idx = _listView->currentIndex();
            if (!idx.isValid() && _model && _model->rowCount() > 0) {
                idx = _model->index(0, 0);
                _listView->setCurrentIndex(idx);
            }
            if (idx.isValid()) {
                const auto kind = static_cast<GuildRailRowKind>(idx.data(RailRowKindRole).toInt());
                if (kind == GuildRailRowKind::FriendsEntry) {
                    emit friendsSelected();
                    return true;
                }
                if (kind == GuildRailRowKind::Guild) {
                    emit guildSelected(idx.data(RailGuildIdRole).toString());
                    return true;
                }
                if (kind == GuildRailRowKind::AddGuild) {
                    emit createOrJoinGuildRequested();
                    return true;
                }
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void GuildRailView::paintEvent(QPaintEvent *) {
    QPainter p(this);
    const auto pal = ChannelUi::resolvePalette();
    p.fillRect(rect(), pal.railBg);
    p.setPen(pal.borderSubtle);
    p.drawLine(width() - 1, 0, width() - 1, height());
}

} // namespace MeetingUI
