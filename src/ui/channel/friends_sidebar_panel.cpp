// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/friends_sidebar_panel.h"

#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtGui/QFontMetrics>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {

// ---------------------------------------------------------------------------
// FriendsFilterListModel
// ---------------------------------------------------------------------------

FriendsFilterListModel::FriendsFilterListModel(QObject *parent)
    : QAbstractListModel(parent) {}

int FriendsFilterListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : 5;
}

QVariant FriendsFilterListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= 5) {
        return {};
    }
    const int row = index.row();
    const auto tab = static_cast<FriendsFilterTab>(row);

    switch (role) {
    case Qt::DisplayRole:
    case Qt::AccessibleTextRole:
        switch (tab) {
        case FriendsFilterTab::Online: return QCoreApplication::translate("MeetingUI", "Online");
        case FriendsFilterTab::All: return QCoreApplication::translate("MeetingUI", "All");
        case FriendsFilterTab::Intimate: return QCoreApplication::translate("MeetingUI", "Close Friends");
        case FriendsFilterTab::Requests: return QCoreApplication::translate("MeetingUI", "Requests");
        case FriendsFilterTab::Blocked: return QCoreApplication::translate("MeetingUI", "Blocked");
        default: return {};
        }
    case FilterTabKindRole:
        return row;
    case FilterCountRole:
        return _counts[static_cast<size_t>(row)];
    case FilterIsBadgeAlertRole:
        return tab == FriendsFilterTab::Requests && _counts[static_cast<size_t>(row)] > 0;
    case FilterIsActiveRole:
        return _activeTab == tab;
    default:
        return {};
    }
}

void FriendsFilterListModel::setCounts(
        int onlineCount,
        int allCount,
        int intimateCount,
        int pendingRequestsCount,
        int blockedCount) {
    const std::array<int, 5> next{
        std::max(0, onlineCount),
        std::max(0, allCount),
        std::max(0, intimateCount),
        std::max(0, pendingRequestsCount),
        std::max(0, blockedCount),
    };
    if (_counts == next) {
        return;
    }
    _counts = next;
    emit dataChanged(index(0, 0), index(4, 0), {FilterCountRole, FilterIsBadgeAlertRole});
}

void FriendsFilterListModel::setActiveTab(FriendsFilterTab tab) {
    if (_activeTab == tab) {
        return;
    }
    _activeTab = tab;
    emit dataChanged(index(0, 0), index(4, 0), {FilterIsActiveRole});
}

// ---------------------------------------------------------------------------
// FriendsFilterItemDelegate
// ---------------------------------------------------------------------------

FriendsFilterItemDelegate::FriendsFilterItemDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {}

QSize FriendsFilterItemDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const {
    return QSize(option.rect.width(), 32);
}

void FriendsFilterItemDelegate::paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    if (!painter || !index.isValid()) {
        return;
    }
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    const QRect r = option.rect.adjusted(8, 1, -8, -1);
    const bool active = index.data(FilterIsActiveRole).toBool();
    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;
    const bool hasFocus = (option.state & QStyle::State_HasFocus) != 0;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    if (active || hovered) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(active ? pal.selectedBg : pal.hoverBg);
        painter->drawRoundedRect(QRectF(r), 7.0, 7.0);
    }
    if (hasFocus) {
        Style::Primitives::drawFocusRing(*painter, QRectF(r), 7.0, pal.lime);
    }

    const auto tab = static_cast<FriendsFilterTab>(index.data(FilterTabKindRole).toInt());
    ChannelUi::Glyph glyph = ChannelUi::Glyph::Users;
    if (tab == FriendsFilterTab::Intimate) glyph = ChannelUi::Glyph::StarFilled;
    else if (tab == FriendsFilterTab::Requests) glyph = ChannelUi::Glyph::UserPlus;
    else if (tab == FriendsFilterTab::Blocked) glyph = ChannelUi::Glyph::CloseCross;

    const QColor fg = active ? pal.textPrimary : pal.textSecondary;
    const QPixmap &ico = _icons.pixmap(glyph, 14, active ? pal.lime : fg, dpr);
    painter->drawPixmap(r.left() + 10, r.center().y() - 7, ico);

    const int count = index.data(FilterCountRole).toInt();
    const bool alertBadge = index.data(FilterIsBadgeAlertRole).toBool();
    int rightLimit = r.right() - 10;

    if (alertBadge) {
        const QString badgeText = count > 99 ? QStringLiteral("99+") : QString::number(count);
        const int bw = ChannelUi::paintPillBadge(
            *painter, rightLimit, r.center().y(), badgeText, pal.danger, Qt::white, 16, 10);
        rightLimit -= (bw + 6);
    } else {
        painter->setFont(ChannelUi::pixelFont(11, QFont::Medium));
        painter->setPen(pal.textMuted);
        const QString cntText = QString::number(count);
        const QFontMetrics cfm(painter->font());
        const int cw = cfm.horizontalAdvance(cntText);
        painter->drawText(QRect(rightLimit - cw, r.top(), cw, r.height()),
                          Qt::AlignVCenter | Qt::AlignRight,
                          cntText);
        rightLimit -= (cw + 6);
    }

    painter->setFont(ChannelUi::pixelFont(13, active ? QFont::DemiBold : QFont::Normal));
    painter->setPen(fg);
    const int textLeft = r.left() + 32;
    const QRect textRect(textLeft, r.top(), std::max(0, rightLimit - textLeft), r.height());
    const QFontMetrics fm(painter->font());
    painter->drawText(
        textRect,
        Qt::AlignVCenter | Qt::AlignLeft,
        fm.elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, textRect.width()));

    painter->restore();
}

bool FriendsFilterItemDelegate::editorEvent(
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
            emit tabClicked(static_cast<FriendsFilterTab>(index.data(FilterTabKindRole).toInt()));
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// DmThreadListModel
// ---------------------------------------------------------------------------

DmThreadListModel::DmThreadListModel(QObject *parent)
    : QAbstractListModel(parent) {}

int DmThreadListModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(_threads.size());
}

QVariant DmThreadListModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_threads.size())) {
        return {};
    }
    const auto &t = _threads[static_cast<size_t>(index.row())];
    switch (role) {
    case Qt::DisplayRole:
    case Qt::AccessibleTextRole:
    case DmDisplayNameRole:
        return t.displayName();
    case Qt::ToolTipRole:
        return t.lastPreview.isEmpty()
            ? t.displayName()
            : QStringLiteral("%1 — %2").arg(t.displayName(), t.lastPreview);
    case DmThreadIdRole:
        return t.threadId;
    case DmPeerUserIdRole:
        return t.peerUserId;
    case DmIsSystemRole:
        return t.isSystem;
    case DmSystemBadgeRole:
        return t.systemBadge;
    case DmOnlineRole:
        return t.online;
    case DmLastPreviewRole:
        return t.lastPreview;
    case DmUnreadCountRole:
        return std::max(0, t.unreadCount);
    case DmIsSelectedRole:
        return !_selectedThreadId.isEmpty() && t.threadId == _selectedThreadId;
    default:
        return {};
    }
}

void DmThreadListModel::setThreads(
        const std::vector<OpenMeeting::DmThread> &threads,
        const QString &selectedThreadId) {
    _selectedThreadId = selectedThreadId;
    if (threads.size() == _threads.size()) {
        _threads = threads;
        if (!_threads.empty()) {
            emit dataChanged(index(0, 0), index(static_cast<int>(_threads.size()) - 1, 0));
        }
        return;
    }
    if (threads.size() > _threads.size()) {
        const int oldCount = static_cast<int>(_threads.size());
        const int newCount = static_cast<int>(threads.size());
        beginInsertRows(QModelIndex(), oldCount, newCount - 1);
        _threads = threads;
        endInsertRows();
        if (oldCount > 0) {
            emit dataChanged(index(0, 0), index(oldCount - 1, 0));
        }
        return;
    }
    const int oldCount = static_cast<int>(_threads.size());
    const int newCount = static_cast<int>(threads.size());
    beginRemoveRows(QModelIndex(), newCount, oldCount - 1);
    _threads = threads;
    endRemoveRows();
    if (newCount > 0) {
        emit dataChanged(index(0, 0), index(newCount - 1, 0));
    }
}

void DmThreadListModel::setSelectedThreadId(const QString &selectedThreadId) {
    if (_selectedThreadId == selectedThreadId) {
        return;
    }
    _selectedThreadId = selectedThreadId;
    if (!_threads.empty()) {
        emit dataChanged(index(0, 0), index(static_cast<int>(_threads.size()) - 1, 0), {DmIsSelectedRole});
    }
}

// ---------------------------------------------------------------------------
// DmThreadItemDelegate
// ---------------------------------------------------------------------------

DmThreadItemDelegate::DmThreadItemDelegate(QObject *parent)
    : QStyledItemDelegate(parent) {}

QSize DmThreadItemDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const {
    return QSize(option.rect.width(), 48);
}

void DmThreadItemDelegate::paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    if (!painter || !index.isValid()) {
        return;
    }
    const auto pal = ChannelUi::resolvePalette();
    const QRect r = option.rect.adjusted(8, 2, -8, -2);
    const bool selected = index.data(DmIsSelectedRole).toBool();
    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;
    const bool hasFocus = (option.state & QStyle::State_HasFocus) != 0;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    if (selected || hovered) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(selected ? pal.selectedBg : pal.hoverBg);
        painter->drawRoundedRect(QRectF(r), 8.0, 8.0);
    }
    if (hasFocus) {
        Style::Primitives::drawFocusRing(*painter, QRectF(r), 8.0, pal.lime);
    }

    const QString peerId = index.data(DmPeerUserIdRole).toString();
    const QString name = index.data(DmDisplayNameRole).toString();
    const bool online = index.data(DmOnlineRole).toBool();
    const QRectF avatarRect(r.left() + 8.0, r.center().y() - 16.0, 32.0, 32.0);
    InitialsAvatarPainter::paintAvatar(
        *painter,
        avatarRect,
        peerId.isEmpty() ? name : peerId,
        name,
        online ? OpenMeeting::PresenceStatus::Online : OpenMeeting::PresenceStatus::Offline,
        selected ? pal.selectedBg : pal.sidebarBg);

    int rightLimit = r.right() - 8;
    const int unread = index.data(DmUnreadCountRole).toInt();
    if (unread > 0) {
        const QString badgeText = unread > 99 ? QStringLiteral("99+") : QString::number(unread);
        const int bw = ChannelUi::paintPillBadge(
            *painter, rightLimit, r.center().y(), badgeText, pal.danger, Qt::white, 16, 10);
        rightLimit -= (bw + 6);
    }

    const int textLeft = qRound(avatarRect.right() + 9.0);
    const int availW = std::max(0, rightLimit - textLeft);

    // Line 1: Nickname + optional system/official badge
    const bool isSystem = index.data(DmIsSystemRole).toBool();
    QString sysBadge = index.data(DmSystemBadgeRole).toString().trimmed();
    if (isSystem && sysBadge.isEmpty()) {
        sysBadge = QCoreApplication::translate("MeetingUI", "Official");
    }

    int badgeW = 0;
    if (!sysBadge.isEmpty()) {
        badgeW = ChannelUi::paintPillBadge(
            *painter,
            textLeft + availW,
            r.top() + 14,
            sysBadge,
            pal.accentSoft,
            pal.accent,
            15,
            10);
    }

    painter->setFont(ChannelUi::pixelFont(13, selected ? QFont::DemiBold : QFont::Medium));
    painter->setPen(pal.textPrimary);
    const QFontMetrics nameFm(painter->font());
    const int nameMaxW = std::max(0, availW - (badgeW > 0 ? badgeW + 4 : 0));
    painter->drawText(
        QRect(textLeft, r.top() + 5, nameMaxW, 18),
        Qt::AlignVCenter | Qt::AlignLeft,
        nameFm.elidedText(name, Qt::ElideRight, nameMaxW));

    // Line 2: Latest message preview
    const QString preview = index.data(DmLastPreviewRole).toString().trimmed();
    painter->setFont(ChannelUi::pixelFont(11, QFont::Normal));
    painter->setPen(unread > 0 ? pal.textSecondary : pal.textMuted);
    const QFontMetrics prevFm(painter->font());
    const QString prevDisplay = preview.isEmpty()
        ? QCoreApplication::translate("MeetingUI", "Click to start direct message")
        : preview;
    painter->drawText(
        QRect(textLeft, r.top() + 24, availW, 16),
        Qt::AlignVCenter | Qt::AlignLeft,
        prevFm.elidedText(prevDisplay, Qt::ElideRight, availW));

    painter->restore();
}

bool DmThreadItemDelegate::editorEvent(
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
            emit threadClicked(index.data(DmThreadIdRole).toString());
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// FriendsSidebarPanel
// ---------------------------------------------------------------------------

FriendsSidebarPanel::FriendsSidebarPanel(QWidget *parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("channelFriendsSidebarPanel"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 4);
    root->setSpacing(0);

    // Top identity + quick search header (44px)
    auto *header = new QWidget(this);
    header->setFixedHeight(44);
    auto *headerRow = new QHBoxLayout(header);
    headerRow->setContentsMargins(14, 0, 10, 0);
    headerRow->setSpacing(4);

    _selfNameLabel = new QLabel(header);
    _selfNameLabel->setFont(ChannelUi::pixelFont(14, QFont::DemiBold));
    headerRow->addWidget(_selfNameLabel, 0, Qt::AlignVCenter);

    _selfTagLabel = new QLabel(header);
    _selfTagLabel->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    headerRow->addWidget(_selfTagLabel, 0, Qt::AlignVCenter);

    headerRow->addStretch(1);

    _quickSearchBtn = new QPushButton(header);
    _quickSearchBtn->setObjectName(QStringLiteral("friendsQuickSwitcherBtn"));
    _quickSearchBtn->setFixedSize(26, 26);
    _quickSearchBtn->setCursor(Qt::PointingHandCursor);
    _quickSearchBtn->setFlat(true);
    connect(_quickSearchBtn, &QPushButton::clicked, this, &FriendsSidebarPanel::quickSwitcherRequested);
    headerRow->addWidget(_quickSearchBtn, 0, Qt::AlignVCenter);
    root->addWidget(header);

    // Friends section bar
    auto *friendsHead = new QWidget(this);
    friendsHead->setFixedHeight(32);
    auto *friendsHeadRow = new QHBoxLayout(friendsHead);
    friendsHeadRow->setContentsMargins(14, 4, 12, 2);
    friendsHeadRow->setSpacing(6);

    _friendsTitleLabel = new QLabel(friendsHead);
    _friendsTitleLabel->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    friendsHeadRow->addWidget(_friendsTitleLabel, 0, Qt::AlignVCenter);
    friendsHeadRow->addStretch(1);

    _addFriendBtn = new QPushButton(friendsHead);
    _addFriendBtn->setObjectName(QStringLiteral("channelFriendsAddPillBtn"));
    _addFriendBtn->setFixedHeight(22);
    _addFriendBtn->setCursor(Qt::PointingHandCursor);
    connect(_addFriendBtn, &QPushButton::clicked, this, &FriendsSidebarPanel::addFriendRequested);
    friendsHeadRow->addWidget(_addFriendBtn, 0, Qt::AlignVCenter);
    root->addWidget(friendsHead);

    // Friends 5-row MVD filter list
    _filterListView = new QListView(this);
    _filterListView->setObjectName(QStringLiteral("channelFriendsFilterListView"));
    _filterListView->setFrameShape(QFrame::NoFrame);
    _filterListView->setFixedHeight(5 * 32 + 4);
    _filterListView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _filterListView->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _filterListView->setMouseTracking(true);
    _filterListView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _filterListView->viewport()->setAutoFillBackground(false);

    _filterModel = new FriendsFilterListModel(_filterListView);
    _filterDelegate = new FriendsFilterItemDelegate(_filterListView);
    _filterListView->setModel(_filterModel);
    _filterListView->setItemDelegate(_filterDelegate);
    _filterListView->installEventFilter(this);
    connect(_filterDelegate, &FriendsFilterItemDelegate::tabClicked,
            this, &FriendsSidebarPanel::filterTabSelected);
    root->addWidget(_filterListView);

    // Direct Messages section bar
    auto *dmHead = new QWidget(this);
    dmHead->setFixedHeight(32);
    auto *dmHeadRow = new QHBoxLayout(dmHead);
    dmHeadRow->setContentsMargins(14, 8, 10, 2);
    dmHeadRow->setSpacing(6);

    _dmTitleLabel = new QLabel(dmHead);
    _dmTitleLabel->setFont(ChannelUi::pixelFont(12, QFont::DemiBold));
    dmHeadRow->addWidget(_dmTitleLabel, 0, Qt::AlignVCenter);
    dmHeadRow->addStretch(1);

    _newDmBtn = new QPushButton(dmHead);
    _newDmBtn->setObjectName(QStringLiteral("channelNewDmButton"));
    _newDmBtn->setFixedSize(22, 22);
    _newDmBtn->setCursor(Qt::PointingHandCursor);
    _newDmBtn->setFlat(true);
    connect(_newDmBtn, &QPushButton::clicked, this, &FriendsSidebarPanel::newDmRequested);
    dmHeadRow->addWidget(_newDmBtn, 0, Qt::AlignVCenter);
    root->addWidget(dmHead);

    // DM Thread List MVD
    _dmListView = new QListView(this);
    _dmListView->setObjectName(QStringLiteral("channelDmThreadListView"));
    _dmListView->setFrameShape(QFrame::NoFrame);
    _dmListView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _dmListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _dmListView->setMouseTracking(true);
    _dmListView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _dmListView->viewport()->setAutoFillBackground(false);

    _dmModel = new DmThreadListModel(_dmListView);
    _dmDelegate = new DmThreadItemDelegate(_dmListView);
    _dmListView->setModel(_dmModel);
    _dmListView->setItemDelegate(_dmDelegate);
    _dmListView->installEventFilter(this);
    connect(_dmDelegate, &DmThreadItemDelegate::threadClicked,
            this, &FriendsSidebarPanel::dmThreadSelected);
    root->addWidget(_dmListView, 1);

    retranslateUi();
    refreshTheme();
}

bool FriendsSidebarPanel::eventFilter(QObject *watched, QEvent *event) {
    if (event && event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (!ke->isAutoRepeat() &&
            (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter || ke->key() == Qt::Key_Space)) {
            if (watched == _filterListView && _filterListView) {
                QModelIndex idx = _filterListView->currentIndex();
                if (!idx.isValid() && _filterModel && _filterModel->rowCount() > 0) {
                    idx = _filterModel->index(0, 0);
                    _filterListView->setCurrentIndex(idx);
                }
                if (idx.isValid()) {
                    emit filterTabSelected(
                        static_cast<FriendsFilterTab>(idx.data(FilterTabKindRole).toInt()));
                    return true;
                }
            } else if (watched == _dmListView && _dmListView) {
                QModelIndex idx = _dmListView->currentIndex();
                if (!idx.isValid() && _dmModel && _dmModel->rowCount() > 0) {
                    idx = _dmModel->index(0, 0);
                    _dmListView->setCurrentIndex(idx);
                }
                if (idx.isValid()) {
                    const QString tid = idx.data(DmThreadIdRole).toString();
                    if (!tid.isEmpty()) {
                        emit dmThreadSelected(tid);
                        return true;
                    }
                }
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void FriendsSidebarPanel::setSelfIdentityText(const QString &nickname, const QString &accountTag) {
    if (_selfNameLabel) {
        const QFontMetrics fm(_selfNameLabel->font());
        _selfNameLabel->setText(fm.elidedText(nickname, Qt::ElideRight, 130));
    }
    if (_selfTagLabel) {
        _selfTagLabel->setText(accountTag.isEmpty() ? QString() : QStringLiteral("#%1").arg(accountTag));
    }
}

void FriendsSidebarPanel::setFriendFilterCounts(
        int onlineCount,
        int allCount,
        int intimateCount,
        int pendingRequestsCount,
        int blockedCount) {
    if (_filterModel) {
        _filterModel->setCounts(
            onlineCount, allCount, intimateCount, pendingRequestsCount, blockedCount);
    }
}

void FriendsSidebarPanel::setActiveTab(FriendsFilterTab tab) {
    if (_filterModel) {
        _filterModel->setActiveTab(tab);
    }
    if (tab != FriendsFilterTab::DirectMessage && _dmModel) {
        _dmModel->setSelectedThreadId(QString());
    }
}

void FriendsSidebarPanel::setDmThreads(
        const std::vector<OpenMeeting::DmThread> &threads,
        const QString &selectedThreadId) {
    if (_dmModel) {
        _dmModel->setThreads(threads, selectedThreadId);
    }
}

void FriendsSidebarPanel::refreshTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = devicePixelRatioF();

    if (_selfNameLabel) {
        _selfNameLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent;").arg(pal.textPrimary.name()));
    }
    if (_selfTagLabel) {
        _selfTagLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent;").arg(pal.textMuted.name()));
    }
    if (_friendsTitleLabel) {
        _friendsTitleLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent;").arg(pal.textMuted.name()));
    }
    if (_dmTitleLabel) {
        _dmTitleLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent;").arg(pal.textMuted.name()));
    }
    if (_addFriendBtn) {
        _addFriendBtn->setFont(ChannelUi::pixelFont(11, QFont::Bold));
        _addFriendBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 11px; padding: 0 10px; }"
            "QPushButton:hover { background: %3; }")
            .arg(pal.lime.name(), pal.limeInk.name(), pal.limeHover.name()));
    }
    if (_quickSearchBtn) {
        _quickSearchBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::Search, 14, pal.textSecondary, dpr)));
        _quickSearchBtn->setIconSize(QSize(14, 14));
    }
    if (_newDmBtn) {
        _newDmBtn->setIcon(QIcon(_icons.pixmap(ChannelUi::Glyph::Plus, 13, pal.textSecondary, dpr)));
        _newDmBtn->setIconSize(QSize(13, 13));
    }
    if (_filterListView && _filterListView->viewport()) {
        _filterListView->viewport()->update();
    }
    if (_dmListView && _dmListView->viewport()) {
        _dmListView->viewport()->update();
    }
    update();
}

void FriendsSidebarPanel::retranslateUi() {
    setAccessibleName(QCoreApplication::translate("MeetingUI", "Friends Filter and Direct Messages Sidebar"));
    if (_friendsTitleLabel) {
        _friendsTitleLabel->setText(QCoreApplication::translate("MeetingUI", "Friends"));
    }
    if (_addFriendBtn) {
        _addFriendBtn->setText(QCoreApplication::translate("MeetingUI", "Add Friend"));
        _addFriendBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Add Friend"));
    }
    if (_dmTitleLabel) {
        _dmTitleLabel->setText(QCoreApplication::translate("MeetingUI", "Direct Messages"));
    }
    if (_newDmBtn) {
        _newDmBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Start New Direct Message"));
        _newDmBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Start New Direct Message"));
    }
    if (_quickSearchBtn) {
        _quickSearchBtn->setToolTip(QCoreApplication::translate("MeetingUI", "Quick Switcher (Ctrl+K)"));
        _quickSearchBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Quick Switcher (Ctrl+K)"));
    }
    if (_filterListView) {
        _filterListView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Friends Category Filter List"));
    }
    if (_dmListView) {
        _dmListView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Direct Message Conversations List"));
    }
}

} // namespace MeetingUI
