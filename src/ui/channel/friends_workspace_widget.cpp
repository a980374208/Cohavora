// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/friends_workspace_widget.h"

#include "src/core/call_invite_controller.h"
#include "src/core/contact_catalog_controller.h"
#include "src/core/dm/direct_message_controller.h"
#include "src/core/guild/channel_voice_session_controller.h"
#include "src/core/presence_watch_controller.h"
#include "src/net/session_manager.h"
#include "src/ui/contacts/contact_request_item_delegate.h"
#include "src/ui/contacts/contact_request_list_model.h"
#include "src/ui/contacts/initials_avatar_painter.h"
#include "src/ui/style/style_primitives.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QPointer>
#include <QtGui/QClipboard>
#include <QtGui/QFontMetrics>
#include <QtGui/QGuiApplication>
#include <QtGui/QKeyEvent>
#include <QtGui/QMouseEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QApplication>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QMenu>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>

namespace MeetingUI {

// ---------------------------------------------------------------------------
// FriendDirectoryModel
// ---------------------------------------------------------------------------

FriendDirectoryModel::FriendDirectoryModel(QObject *parent)
    : QAbstractListModel(parent) {}

int FriendDirectoryModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(_items.size());
}

QVariant FriendDirectoryModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= static_cast<int>(_items.size())) {
        return {};
    }
    const auto &it = _items[static_cast<size_t>(index.row())];
    switch (role) {
    case Qt::DisplayRole:
    case Qt::AccessibleTextRole:
    case FriendDisplayNameRole:
        return it.displayName;
    case FriendUserIdRole:
        return it.userId;
    case FriendAccountRole:
        return it.account;
    case FriendSignatureRole:
        return it.signature;
    case FriendIsIntimateRole:
        return it.isIntimate;
    case FriendIsBlockedRole:
        return it.isBlocked;
    case FriendPresenceStatusRole:
        return static_cast<int>(it.presence);
    default:
        return {};
    }
}

void FriendDirectoryModel::setContacts(
        const std::vector<OpenMeeting::ContactRelation> &contacts,
        const OpenMeeting::PresenceWatchController *presence) {
    std::vector<Item> next;
    next.reserve(contacts.size());
    for (const auto &c : contacts) {
        Item item;
        item.userId = c.targetUserId;
        item.displayName = c.effectiveDisplayName();
        item.account = c.profile ? c.profile->account : QString();
        item.signature = c.profile ? c.profile->signature : QString();
        item.isIntimate = c.isIntimate;
        item.isBlocked = c.isBlocked;
        item.presence = presence
            ? presence->statusFor(c.targetUserId)
            : OpenMeeting::PresenceStatus::Offline;
        next.push_back(std::move(item));
    }

    if (next == _items) {
        return;
    }
    if (next.size() == _items.size()) {
        _items = std::move(next);
        if (!_items.empty()) {
            emit dataChanged(index(0, 0), index(static_cast<int>(_items.size()) - 1, 0));
        }
        return;
    }
    if (next.size() > _items.size()) {
        const int oldCnt = static_cast<int>(_items.size());
        const int newCnt = static_cast<int>(next.size());
        beginInsertRows(QModelIndex(), oldCnt, newCnt - 1);
        _items = std::move(next);
        endInsertRows();
        if (oldCnt > 0) {
            emit dataChanged(index(0, 0), index(oldCnt - 1, 0));
        }
        return;
    }
    const int oldCnt = static_cast<int>(_items.size());
    const int newCnt = static_cast<int>(next.size());
    beginRemoveRows(QModelIndex(), newCnt, oldCnt - 1);
    _items = std::move(next);
    endRemoveRows();
    if (newCnt > 0) {
        emit dataChanged(index(0, 0), index(newCnt - 1, 0));
    }
}

// ---------------------------------------------------------------------------
// FriendDirectoryProxyModel
// ---------------------------------------------------------------------------

FriendDirectoryProxyModel::FriendDirectoryProxyModel(QObject *parent)
    : QSortFilterProxyModel(parent) {}

void FriendDirectoryProxyModel::setFilterTab(FriendsFilterTab tab) {
    if (_tab == tab) {
        return;
    }
    _tab = tab;
    invalidateFilter();
}

void FriendDirectoryProxyModel::setSearchKeyword(const QString &keyword) {
    const QString trimmed = keyword.trimmed();
    if (_keyword == trimmed) {
        return;
    }
    _keyword = trimmed;
    invalidateFilter();
}

bool FriendDirectoryProxyModel::filterAcceptsRow(
        int sourceRow,
        const QModelIndex &sourceParent) const {
    const QModelIndex idx = sourceModel()->index(sourceRow, 0, sourceParent);
    if (!idx.isValid()) {
        return false;
    }
    const bool blocked = idx.data(FriendIsBlockedRole).toBool();
    if (_tab == FriendsFilterTab::Blocked) {
        return blocked;
    }
    if (blocked) {
        return false;
    }

    const auto presence = static_cast<OpenMeeting::PresenceStatus>(
        idx.data(FriendPresenceStatusRole).toInt());
    if (_tab == FriendsFilterTab::Online && presence == OpenMeeting::PresenceStatus::Offline) {
        return false;
    }
    if (_tab == FriendsFilterTab::Intimate && !idx.data(FriendIsIntimateRole).toBool()) {
        return false;
    }

    if (!_keyword.isEmpty()) {
        const QString name = idx.data(FriendDisplayNameRole).toString();
        const QString acc = idx.data(FriendAccountRole).toString();
        const QString uid = idx.data(FriendUserIdRole).toString();
        if (!name.contains(_keyword, Qt::CaseInsensitive) &&
            !acc.contains(_keyword, Qt::CaseInsensitive) &&
            !uid.contains(_keyword, Qt::CaseInsensitive)) {
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// FriendDirectoryDelegate
// ---------------------------------------------------------------------------

FriendDirectoryDelegate::FriendDirectoryDelegate(bool blockedMode, QObject *parent)
    : QStyledItemDelegate(parent)
    , _blockedMode(blockedMode) {}

QSize FriendDirectoryDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const {
    return QSize(option.rect.width(), 60);
}

FriendDirectoryDelegate::ButtonRects FriendDirectoryDelegate::buttonRectsForRow(
        const QRect &cardRect) const {
    ButtonRects b;
    const int cy = cardRect.center().y();
    int rx = cardRect.right() - 12;

    if (_blockedMode) {
        b.unblockRect = QRect(rx - 76, cy - 14, 76, 28);
        return b;
    }

    b.moreRect = QRect(rx - 30, cy - 14, 30, 28);
    rx -= 36;
    b.callRect = QRect(rx - 64, cy - 14, 64, 28);
    rx -= 70;
    b.voiceInviteRect = QRect(rx - 68, cy - 14, 68, 28);
    rx -= 74;
    b.dmRect = QRect(rx - 62, cy - 14, 62, 28);
    return b;
}

void FriendDirectoryDelegate::paint(
        QPainter *painter,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) const {
    if (!painter || !index.isValid()) {
        return;
    }
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
    const QRect card = option.rect.adjusted(16, 3, -16, -3);
    const bool hovered = (option.state & QStyle::State_MouseOver) != 0;
    const bool hasFocus = (option.state & QStyle::State_HasFocus) != 0;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    painter->setPen(QPen(pal.borderSubtle, 1.0));
    painter->setBrush(hovered ? pal.hoverBg : pal.cardBg);
    painter->drawRoundedRect(QRectF(card), 10.0, 10.0);
    if (hasFocus) {
        Style::Primitives::drawFocusRing(*painter, QRectF(card), 10.0, pal.lime);
    }

    const QString userId = index.data(FriendUserIdRole).toString();
    const QString name = index.data(FriendDisplayNameRole).toString();
    const QString account = index.data(FriendAccountRole).toString();
    const QString sig = index.data(FriendSignatureRole).toString().trimmed();
    const bool intimate = index.data(FriendIsIntimateRole).toBool();
    const auto presence = static_cast<OpenMeeting::PresenceStatus>(
        index.data(FriendPresenceStatusRole).toInt());

    const QRectF avatarRect(card.left() + 12.0, card.center().y() - 18.0, 36.0, 36.0);
    InitialsAvatarPainter::paintAvatar(
        *painter,
        avatarRect,
        userId.isEmpty() ? name : userId,
        name,
        _blockedMode ? std::nullopt : std::optional<OpenMeeting::PresenceStatus>(presence),
        hovered ? pal.hoverBg : pal.cardBg);

    const auto btns = buttonRectsForRow(card);

    auto drawActionChip = [&](const QRect &rect, const QString &label, ChannelUi::Glyph glyph, bool hasGlyph) {
        painter->setPen(QPen(pal.border, 1.0));
        painter->setBrush(pal.cardAltBg);
        painter->drawRoundedRect(QRectF(rect), 7.0, 7.0);

        if (hasGlyph && label.isEmpty()) {
            const QPixmap &pix = _icons.pixmap(glyph, 14, pal.textSecondary, dpr);
            painter->drawPixmap(rect.center().x() - 7, rect.center().y() - 7, pix);
            return;
        }
        painter->setFont(ChannelUi::pixelFont(12, QFont::Medium));
        painter->setPen(pal.textPrimary);
        painter->drawText(rect, Qt::AlignCenter, label);
    };

    int rightLimit = card.right() - 16;
    if (_blockedMode) {
        drawActionChip(
            btns.unblockRect,
            QCoreApplication::translate("MeetingUI", "Unblock"),
            ChannelUi::Glyph::CloseCross,
            false);
        rightLimit = btns.unblockRect.left() - 10;
    } else {
        drawActionChip(btns.dmRect, QCoreApplication::translate("MeetingUI", "Message"), ChannelUi::Glyph::ChatBubble, false);
        drawActionChip(btns.voiceInviteRect, QCoreApplication::translate("MeetingUI", "Voice"), ChannelUi::Glyph::Speaker, false);
        drawActionChip(btns.callRect, QCoreApplication::translate("MeetingUI", "Call"), ChannelUi::Glyph::PhoneCall, false);
        drawActionChip(btns.moreRect, QString(), ChannelUi::Glyph::MoreDots, true);
        rightLimit = btns.dmRect.left() - 10;
    }

    const int textLeft = qRound(avatarRect.right() + 12.0);
    const int availW = std::max(40, rightLimit - textLeft);

    // Line 1: Name + #Account + Intimate badge
    painter->setFont(ChannelUi::pixelFont(13, QFont::DemiBold));
    painter->setPen(pal.textPrimary);
    const QFontMetrics nfm(painter->font());
    const QString elidedName = nfm.elidedText(name, Qt::ElideRight, std::max(40, availW - 90));
    painter->drawText(QRect(textLeft, card.top() + 8, availW, 18),
                      Qt::AlignVCenter | Qt::AlignLeft,
                      elidedName);

    int nx = textLeft + nfm.horizontalAdvance(elidedName) + 6;
    if (!account.isEmpty() && nx + 40 < rightLimit) {
        painter->setFont(ChannelUi::pixelFont(11, QFont::Normal));
        painter->setPen(pal.textMuted);
        const QString tag = QStringLiteral("#%1").arg(account);
        const QFontMetrics tfm(painter->font());
        const int tw = tfm.horizontalAdvance(tag);
        painter->drawText(QRect(nx, card.top() + 8, std::max(0, rightLimit - nx), 18),
                          Qt::AlignVCenter | Qt::AlignLeft,
                          tag);
        nx += tw + 6;
    }
    if (intimate && !_blockedMode && nx + 38 < rightLimit) {
        ChannelUi::paintPillBadge(
            *painter,
            nx + 36,
            card.top() + 17,
            QCoreApplication::translate("MeetingUI", "Close"),
            pal.limeSoft,
            pal.lime,
            15,
            10);
    }

    // Line 2: Presence label + signature
    painter->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    painter->setPen(pal.textMuted);
    const QString subText = _blockedMode
        ? QCoreApplication::translate("MeetingUI", "Blocked all direct messages and call requests from this user")
        : (sig.isEmpty() ? InitialsAvatarPainter::presenceLabel(presence)
                         : QStringLiteral("%1 · %2").arg(InitialsAvatarPainter::presenceLabel(presence), sig));
    const QFontMetrics sfm(painter->font());
    painter->drawText(
        QRect(textLeft, card.top() + 28, availW, 18),
        Qt::AlignVCenter | Qt::AlignLeft,
        sfm.elidedText(subText, Qt::ElideRight, availW));

    painter->restore();
}

bool FriendDirectoryDelegate::editorEvent(
        QEvent *event,
        QAbstractItemModel *,
        const QStyleOptionViewItem &option,
        const QModelIndex &index) {
    if (!event || !index.isValid()) {
        return false;
    }
    if (event->type() != QEvent::MouseButtonRelease) {
        return false;
    }
    auto *me = static_cast<QMouseEvent *>(event);
    const QRect card = option.rect.adjusted(16, 3, -16, -3);
    const auto btns = buttonRectsForRow(card);
    const QPoint pos = me->pos();
    const QPoint globalPos = ChannelUi::mouseGlobalPos(me);
    const QString userId = index.data(FriendUserIdRole).toString();
    const QString name = index.data(FriendDisplayNameRole).toString();
    const bool intimate = index.data(FriendIsIntimateRole).toBool();

    if (me->button() != Qt::LeftButton) {
        return false;
    }

    if (_blockedMode) {
        if (btns.unblockRect.contains(pos)) {
            emit unblockClicked(userId);
            return true;
        }
        return false;
    }

    if (btns.dmRect.contains(pos)) {
        emit dmClicked(userId);
        return true;
    }
    if (btns.voiceInviteRect.contains(pos)) {
        emit pullToVoiceClicked(userId, name);
        return true;
    }
    if (btns.callRect.contains(pos)) {
        QWidget *menuParent = const_cast<QWidget *>(option.widget);
        auto *menu = new QMenu(menuParent);
        menu->setAttribute(Qt::WA_DeleteOnClose, true);
        AppTheme::styleMenu(
            *menu,
            AppTheme::effectiveTheme() == AppTheme::Theme::Dark
                ? AppTheme::Tone::Dark
                : AppTheme::Tone::Light);
        auto *audioAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Voice Call"));
        connect(audioAct, &QAction::triggered, this, [this, userId] {
            emit audioCallClicked(userId);
        });
        auto *videoAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Video Call"));
        connect(videoAct, &QAction::triggered, this, [this, userId] {
            emit videoCallClicked(userId);
        });
        const QPoint popupPos = option.widget
            ? option.widget->mapToGlobal(btns.callRect.bottomLeft())
            : globalPos;
        menu->popup(popupPos);
        return true;
    }
    if (btns.moreRect.contains(pos)) {
        emit moreMenuClicked(userId, name, intimate, globalPos);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// FriendsWorkspaceWidget
// ---------------------------------------------------------------------------

FriendsWorkspaceWidget::FriendsWorkspaceWidget(
        OpenMeeting::ContactCatalogController *contacts,
        OpenMeeting::PresenceWatchController *presence,
        OpenMeeting::DirectMessageController *directMessages,
        OpenMeeting::CallInviteController *callInvite,
        OpenMeeting::ChannelVoiceSessionController *voiceSession,
        QWidget *parent)
    : QWidget(parent)
    , _contacts(contacts)
    , _presence(presence)
    , _directMessages(directMessages)
    , _callInvite(callInvite)
    , _voiceSession(voiceSession) {
    setObjectName(QStringLiteral("channelFriendsWorkspaceWidget"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    _stack = new QStackedWidget(this);
    root->addWidget(_stack, 1);

    // -----------------------------------------------------------------------
    // Page 0: Friends Directory (Online / All / Intimate) — 100% MVD
    // -----------------------------------------------------------------------
    _directoryPage = new QWidget(_stack);
    auto *dirLay = new QVBoxLayout(_directoryPage);
    dirLay->setContentsMargins(0, 0, 0, 0);
    dirLay->setSpacing(0);

    auto *dirTop = new QWidget(_directoryPage);
    dirTop->setFixedHeight(48);
    auto *dirTopRow = new QHBoxLayout(dirTop);
    dirTopRow->setContentsMargins(20, 0, 20, 0);
    dirTopRow->setSpacing(10);

    _directoryTitleLabel = new QLabel(dirTop);
    _directoryTitleLabel->setFont(ChannelUi::pixelFont(14, QFont::Bold));
    dirTopRow->addWidget(_directoryTitleLabel, 0, Qt::AlignVCenter);
    dirTopRow->addStretch(1);

    _directorySearchEdit = new QLineEdit(dirTop);
    _directorySearchEdit->setObjectName(QStringLiteral("channelFriendsSearchEdit"));
    _directorySearchEdit->setFixedSize(220, 30);
    _directorySearchEdit->setClearButtonEnabled(true);
    dirTopRow->addWidget(_directorySearchEdit, 0, Qt::AlignVCenter);
    dirLay->addWidget(dirTop);

    _directoryListView = new QListView(_directoryPage);
    _directoryListView->setObjectName(QStringLiteral("channelFriendDirectoryListView"));
    _directoryListView->setFrameShape(QFrame::NoFrame);
    _directoryListView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _directoryListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _directoryListView->setSelectionMode(QAbstractItemView::NoSelection);
    _directoryListView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _directoryListView->setMouseTracking(true);
    _directoryListView->setContextMenuPolicy(Qt::CustomContextMenu);
    _directoryListView->viewport()->setAutoFillBackground(false);

    _directoryModel = new FriendDirectoryModel(this);
    _directoryProxy = new FriendDirectoryProxyModel(_directoryListView);
    _directoryProxy->setSourceModel(_directoryModel);
    _directoryDelegate = new FriendDirectoryDelegate(false, _directoryListView);
    _directoryListView->setModel(_directoryProxy);
    _directoryListView->setItemDelegate(_directoryDelegate);
    _directoryListView->installEventFilter(this);

    connect(_directoryListView, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const auto [idx, globalPos] = ChannelUi::resolveContextMenuTarget(_directoryListView, pos);
        if (!idx.isValid()) return;
        showFriendActionMenu(
            idx.data(FriendUserIdRole).toString(),
            idx.data(FriendDisplayNameRole).toString(),
            idx.data(FriendIsIntimateRole).toBool(),
            globalPos);
    });

    connect(_directorySearchEdit, &QLineEdit::textChanged, this, [this](const QString &q) {
        if (_directoryProxy) {
            _directoryProxy->setSearchKeyword(q);
            showFilterTab(_currentTab);
        }
    });
    connect(_directoryDelegate, &FriendDirectoryDelegate::dmClicked,
            this, &FriendsWorkspaceWidget::openDmWithPeer);
    connect(_directoryDelegate, &FriendDirectoryDelegate::pullToVoiceClicked,
            this, &FriendsWorkspaceWidget::handleInviteFriendToCurrentVoice);
    connect(_directoryDelegate, &FriendDirectoryDelegate::audioCallClicked, this, [this](const QString &uid) {
        if (_callInvite && !uid.isEmpty()) {
            _callInvite->startDirectCall(uid, OpenMeeting::CallMediaType::Audio);
        }
    });
    connect(_directoryDelegate, &FriendDirectoryDelegate::videoCallClicked, this, [this](const QString &uid) {
        if (_callInvite && !uid.isEmpty()) {
            _callInvite->startDirectCall(uid, OpenMeeting::CallMediaType::Video);
        }
    });
    connect(_directoryDelegate, &FriendDirectoryDelegate::moreMenuClicked,
            this, &FriendsWorkspaceWidget::showFriendActionMenu);

    dirLay->addWidget(_directoryListView, 1);
    _stack->addWidget(_directoryPage);

    // -----------------------------------------------------------------------
    // Page 1: Add Friend
    // -----------------------------------------------------------------------
    _addFriendPage = new QWidget(_stack);
    auto *addLay = new QVBoxLayout(_addFriendPage);
    addLay->setContentsMargins(24, 16, 24, 24);
    addLay->setSpacing(12);

    _addFriendTitleLabel = new QLabel(_addFriendPage);
    _addFriendTitleLabel->setFont(ChannelUi::pixelFont(16, QFont::Bold));
    addLay->addWidget(_addFriendTitleLabel);

    _addFriendSelfHintLabel = new QLabel(_addFriendPage);
    _addFriendSelfHintLabel->setFont(ChannelUi::pixelFont(12, QFont::Normal));
    _addFriendSelfHintLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    addLay->addWidget(_addFriendSelfHintLabel);

    auto *addInputRow = new QHBoxLayout();
    addInputRow->setSpacing(8);
    _addFriendIdentifierEdit = new QLineEdit(_addFriendPage);
    _addFriendIdentifierEdit->setObjectName(QStringLiteral("channelAddFriendIdentifierEdit"));
    _addFriendIdentifierEdit->setFixedHeight(36);
    _addFriendIdentifierEdit->setMaxLength(128);
    addInputRow->addWidget(_addFriendIdentifierEdit, 2);

    _addFriendGreetingEdit = new QLineEdit(_addFriendPage);
    _addFriendGreetingEdit->setObjectName(QStringLiteral("channelAddFriendGreetingEdit"));
    _addFriendGreetingEdit->setFixedHeight(36);
    _addFriendGreetingEdit->setMaxLength(128);
    addInputRow->addWidget(_addFriendGreetingEdit, 2);

    _addFriendSubmitBtn = new QPushButton(_addFriendPage);
    _addFriendSubmitBtn->setObjectName(QStringLiteral("channelAddFriendSubmitBtn"));
    _addFriendSubmitBtn->setFixedHeight(36);
    _addFriendSubmitBtn->setCursor(Qt::PointingHandCursor);
    connect(_addFriendSubmitBtn, &QPushButton::clicked,
            this, &FriendsWorkspaceWidget::handleSendAddFriendRequest);
    connect(_addFriendIdentifierEdit, &QLineEdit::returnPressed,
            this, &FriendsWorkspaceWidget::handleSendAddFriendRequest);
    addInputRow->addWidget(_addFriendSubmitBtn, 0);
    addLay->addLayout(addInputRow);

    _addFriendStatusLabel = new QLabel(_addFriendPage);
    _addFriendStatusLabel->setFont(ChannelUi::pixelFont(12, QFont::Medium));
    _addFriendStatusLabel->setWordWrap(true);
    addLay->addWidget(_addFriendStatusLabel);
    addLay->addStretch(1);
    _stack->addWidget(_addFriendPage);

    // -----------------------------------------------------------------------
    // Page 2: Friend Requests (Reuses ContactRequestListModel + ContactRequestItemDelegate)
    // -----------------------------------------------------------------------
    _requestsPage = new QWidget(_stack);
    auto *reqLay = new QVBoxLayout(_requestsPage);
    reqLay->setContentsMargins(0, 0, 0, 0);
    reqLay->setSpacing(0);

    auto *reqTop = new QWidget(_requestsPage);
    reqTop->setFixedHeight(48);
    auto *reqTopRow = new QHBoxLayout(reqTop);
    reqTopRow->setContentsMargins(20, 0, 20, 0);
    _requestsTitleLabel = new QLabel(reqTop);
    _requestsTitleLabel->setFont(ChannelUi::pixelFont(14, QFont::Bold));
    reqTopRow->addWidget(_requestsTitleLabel);
    reqTopRow->addStretch(1);
    reqLay->addWidget(reqTop);

    _requestsListView = new QListView(_requestsPage);
    _requestsListView->setObjectName(QStringLiteral("channelFriendRequestsListView"));
    _requestsListView->setFrameShape(QFrame::NoFrame);
    _requestsListView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _requestsListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _requestsListView->setSelectionMode(QAbstractItemView::NoSelection);
    _requestsListView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _requestsListView->setMouseTracking(true);
    _requestsListView->viewport()->setAutoFillBackground(false);

    _requestsModel = new ContactRequestListModel(_requestsListView);
    _requestsDelegate = new ContactRequestItemDelegate(_requestsListView);
    _requestsListView->setModel(_requestsModel);
    _requestsListView->setItemDelegate(_requestsDelegate);
    _requestsListView->installEventFilter(this);

    connect(_requestsDelegate, &ContactRequestItemDelegate::acceptRequested,
            this, [this](const QString &requestId) {
                if (_contacts && !requestId.isEmpty()) {
                    _contacts->handleContactRequest(requestId, true);
                }
            });
    connect(_requestsDelegate, &ContactRequestItemDelegate::declineRequested,
            this, [this](const QString &requestId) {
                if (_contacts && !requestId.isEmpty()) {
                    _contacts->handleContactRequest(requestId, false);
                }
            });

    reqLay->addWidget(_requestsListView, 1);
    _stack->addWidget(_requestsPage);

    // -----------------------------------------------------------------------
    // Page 3: Blocked Contacts — 100% MVD
    // -----------------------------------------------------------------------
    _blockedPage = new QWidget(_stack);
    auto *blkLay = new QVBoxLayout(_blockedPage);
    blkLay->setContentsMargins(0, 0, 0, 0);
    blkLay->setSpacing(0);

    auto *blkTop = new QWidget(_blockedPage);
    blkTop->setFixedHeight(48);
    auto *blkTopRow = new QHBoxLayout(blkTop);
    blkTopRow->setContentsMargins(20, 0, 20, 0);
    _blockedTitleLabel = new QLabel(blkTop);
    _blockedTitleLabel->setFont(ChannelUi::pixelFont(14, QFont::Bold));
    blkTopRow->addWidget(_blockedTitleLabel);
    blkTopRow->addStretch(1);
    blkLay->addWidget(blkTop);

    _blockedListView = new QListView(_blockedPage);
    _blockedListView->setObjectName(QStringLiteral("channelBlockedFriendsListView"));
    _blockedListView->setFrameShape(QFrame::NoFrame);
    _blockedListView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _blockedListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _blockedListView->setSelectionMode(QAbstractItemView::NoSelection);
    _blockedListView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _blockedListView->setMouseTracking(true);
    _blockedListView->viewport()->setAutoFillBackground(false);

    _blockedProxy = new FriendDirectoryProxyModel(_blockedListView);
    _blockedProxy->setSourceModel(_directoryModel);
    _blockedProxy->setFilterTab(FriendsFilterTab::Blocked);
    _blockedDelegate = new FriendDirectoryDelegate(true, _blockedListView);
    _blockedListView->setModel(_blockedProxy);
    _blockedListView->setItemDelegate(_blockedDelegate);
    _blockedListView->installEventFilter(this);

    connect(_blockedDelegate, &FriendDirectoryDelegate::unblockClicked,
            this, [this](const QString &userId) {
                if (!_contacts || userId.isEmpty()) return;
                OpenMeeting::UpsertContactRelationRequest req;
                req.targetUserId = userId;
                req.isBlocked = false;
                _contacts->upsertRelation(req);
            });

    blkLay->addWidget(_blockedListView, 1);
    _stack->addWidget(_blockedPage);

    // -----------------------------------------------------------------------
    // Page 4: 1v1 Direct Message Chat View — 100% MVD
    // -----------------------------------------------------------------------
    _dmChatPage = new QWidget(_stack);
    auto *dmLay = new QVBoxLayout(_dmChatPage);
    dmLay->setContentsMargins(0, 0, 0, 0);
    dmLay->setSpacing(0);

    auto *dmTop = new QWidget(_dmChatPage);
    dmTop->setFixedHeight(48);
    auto *dmTopRow = new QHBoxLayout(dmTop);
    dmTopRow->setContentsMargins(20, 0, 16, 0);
    dmTopRow->setSpacing(8);

    _dmPeerTitleLabel = new QLabel(dmTop);
    _dmPeerTitleLabel->setFont(ChannelUi::pixelFont(14, QFont::Bold));
    dmTopRow->addWidget(_dmPeerTitleLabel, 0, Qt::AlignVCenter);

    _dmPeerBadgeLabel = new QLabel(dmTop);
    _dmPeerBadgeLabel->setFont(ChannelUi::pixelFont(11, QFont::Bold));
    _dmPeerBadgeLabel->setContentsMargins(6, 1, 6, 1);
    _dmPeerBadgeLabel->hide();
    dmTopRow->addWidget(_dmPeerBadgeLabel, 0, Qt::AlignVCenter);

    dmTopRow->addStretch(1);

    _dmAudioCallBtn = new QPushButton(dmTop);
    _dmAudioCallBtn->setObjectName(QStringLiteral("channelDmAudioCallBtn"));
    _dmAudioCallBtn->setFixedHeight(28);
    _dmAudioCallBtn->setCursor(Qt::PointingHandCursor);
    connect(_dmAudioCallBtn, &QPushButton::clicked, this, [this] {
        if (_callInvite && !_activeDmPeerUserId.isEmpty()) {
            _callInvite->startDirectCall(_activeDmPeerUserId, OpenMeeting::CallMediaType::Audio);
        }
    });
    dmTopRow->addWidget(_dmAudioCallBtn, 0, Qt::AlignVCenter);

    _dmVideoCallBtn = new QPushButton(dmTop);
    _dmVideoCallBtn->setObjectName(QStringLiteral("channelDmVideoCallBtn"));
    _dmVideoCallBtn->setFixedHeight(28);
    _dmVideoCallBtn->setCursor(Qt::PointingHandCursor);
    connect(_dmVideoCallBtn, &QPushButton::clicked, this, [this] {
        if (_callInvite && !_activeDmPeerUserId.isEmpty()) {
            _callInvite->startDirectCall(_activeDmPeerUserId, OpenMeeting::CallMediaType::Video);
        }
    });
    dmTopRow->addWidget(_dmVideoCallBtn, 0, Qt::AlignVCenter);

    dmLay->addWidget(dmTop);

    _dmMessageListView = new QListView(_dmChatPage);
    _dmMessageListView->setObjectName(QStringLiteral("channelDmMessageListView"));
    _dmMessageListView->setFrameShape(QFrame::NoFrame);
    _dmMessageListView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _dmMessageListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    _dmMessageListView->setSelectionMode(QAbstractItemView::NoSelection);
    _dmMessageListView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _dmMessageListView->setMouseTracking(true);
    _dmMessageListView->setUniformItemSizes(false);
    _dmMessageListView->setResizeMode(QListView::Adjust);
    _dmMessageListView->setContextMenuPolicy(Qt::CustomContextMenu);
    _dmMessageListView->viewport()->setAutoFillBackground(false);

    _dmMessageModel = new ChannelMessageListModel(_dmMessageListView);
    _dmMessageDelegate = new ChannelMessageItemDelegate(_dmMessageModel, false, _dmMessageListView);
    _dmMessageDelegate->setAllowPinAndDeleteHover(false);
    _dmMessageDelegate->setAllowReactions(false);
    _dmMessageListView->setModel(_dmMessageModel);
    _dmMessageListView->setItemDelegate(_dmMessageDelegate);
    _dmMessageListView->installEventFilter(this);
    attachChatMediaAndAnimationDriver(_dmMessageListView, _dmMessageModel, _dmMessageDelegate);

    connect(_dmMessageListView, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        const auto [idx, globalPos] = ChannelUi::resolveContextMenuTarget(_dmMessageListView, pos);
        if (!idx.isValid() || !_dmMessageModel) {
            return;
        }
        const UnifiedChatMessage *msg = _dmMessageModel->itemAt(idx.row());
        if (msg && !msg->isDateDivider && msg->kind != QStringLiteral("system") && !msg->deleted) {
            showDmMessageContextMenu(*msg, globalPos);
        }
    });

    connect(_dmMessageDelegate, &ChannelMessageItemDelegate::voiceInviteJoinRequested,
            this, &FriendsWorkspaceWidget::joinVoiceInviteRequested);
    connect(_dmMessageDelegate, &ChannelMessageItemDelegate::replyRequested,
            this, [this](const QString &msgId, const QString &sender, const QString &prev) {
                if (_dmComposer) {
                    _dmComposer->setReplyContext(msgId, sender, prev);
                }
            });
    connect(_dmMessageListView->verticalScrollBar(), &QScrollBar::valueChanged,
            this, [this](int val) {
                if (val == 0 && _directMessages && !_activeDmThreadId.isEmpty() &&
                    _directMessages->hasMoreHistory(_activeDmThreadId)) {
                    _directMessages->loadOlderHistory(_activeDmThreadId);
                }
            });

    dmLay->addWidget(_dmMessageListView, 1);

    _dmComposer = new ChannelChatComposerWidget(_dmChatPage);
    connect(_dmComposer, &ChannelChatComposerWidget::messageSubmitted,
            this, [this](const QString &text, const QString &replyToId, const QStringList &) {
                if (_directMessages && !_activeDmThreadId.isEmpty()) {
                    _directMessages->sendTextMessage(_activeDmThreadId, text, replyToId);
                }
            });
    connect(_dmComposer, &ChannelChatComposerWidget::imageSubmitted,
            this, [this](const QString &imageUrl, int imageWidth, int imageHeight, const QString &replyToId) {
                if (_directMessages && !_activeDmThreadId.isEmpty()) {
                    _directMessages->sendImageMessage(
                        _activeDmThreadId, imageUrl, imageWidth, imageHeight, QString(), replyToId);
                }
            });
    connect(_dmComposer, &ChannelChatComposerWidget::stickerSubmitted,
            this, [this](const QString &stickerId, const QString &replyToId) {
                if (_directMessages && !_activeDmThreadId.isEmpty()) {
                    _directMessages->sendStickerMessage(_activeDmThreadId, stickerId, replyToId);
                }
            });
    connect(_dmComposer, &ChannelChatComposerWidget::sendVoiceInviteRequested,
            this, [this] {
                if (!_directMessages || _activeDmThreadId.isEmpty()) return;
                if (!_voiceSession || !_voiceSession->isInVoiceChannel()) {
                    ChannelUi::showThemedNoticeBox(
                        this,
                        QMessageBox::Information,
                        QCoreApplication::translate("MeetingUI", "Send Voice Channel Invite"),
                        QCoreApplication::translate("MeetingUI", "Join a server voice channel first to send a voice channel invite card."),
                        QStringLiteral("channelDmVoiceInviteNotice"));
                    return;
                }
                _directMessages->sendVoiceInvite(
                    _activeDmThreadId,
                    _voiceSession->activeGuildId(),
                    _voiceSession->activeChannelId(),
                    _voiceSession->activeChannelName());
            });
    dmLay->addWidget(_dmComposer);
    _stack->addWidget(_dmChatPage);

    // Connect controller updates
    if (_contacts) {
        connect(_contacts, &OpenMeeting::ContactCatalogController::contactsChanged,
                this, &FriendsWorkspaceWidget::syncContactsAndPresence);
        connect(_contacts, &OpenMeeting::ContactCatalogController::requestsChanged,
                this, &FriendsWorkspaceWidget::syncContactsAndPresence);
        connect(_contacts, &OpenMeeting::ContactCatalogController::selfProfileChanged,
                this, &FriendsWorkspaceWidget::syncContactsAndPresence);
    }
    if (_presence) {
        connect(_presence, &OpenMeeting::PresenceWatchController::presencesUpdated,
                this, [this](const QStringList &) { syncContactsAndPresence(); });
    }
    if (_directMessages) {
        connect(_directMessages, &OpenMeeting::DirectMessageController::threadsChanged,
                this, &FriendsWorkspaceWidget::syncDmConversation);
        connect(_directMessages, &OpenMeeting::DirectMessageController::messagesChanged,
                this, [this](const QString &tid) {
                    if (tid == _activeDmThreadId) {
                        syncDmConversation();
                    }
                });
    }

    retranslateUi();
    syncContactsAndPresence();
    refreshTheme();
}

void FriendsWorkspaceWidget::showFilterTab(FriendsFilterTab tab) {
    _currentTab = tab;
    if (tab != FriendsFilterTab::DirectMessage) {
        const bool leavingThread = !_activeDmThreadId.isEmpty();
        _activeDmThreadId.clear();
        if (leavingThread && _dmComposer) _dmComposer->resetConversation();
        _activeDmPeerUserId.clear();
    }

    switch (tab) {
    case FriendsFilterTab::Online:
    case FriendsFilterTab::All:
    case FriendsFilterTab::Intimate: {
        _directoryProxy->setFilterTab(tab);
        const int cnt = _directoryProxy->rowCount();
        QString label;
        if (tab == FriendsFilterTab::Online) {
            label = QCoreApplication::translate("MeetingUI", "Online Friends (%1)").arg(cnt);
        } else if (tab == FriendsFilterTab::Intimate) {
            label = QCoreApplication::translate("MeetingUI", "Close Friends (%1)").arg(cnt);
        } else {
            label = QCoreApplication::translate("MeetingUI", "All Friends (%1)").arg(cnt);
        }
        _directoryTitleLabel->setText(label);
        _stack->setCurrentWidget(_directoryPage);
        break;
    }
    case FriendsFilterTab::AddFriend:
        _stack->setCurrentWidget(_addFriendPage);
        _addFriendIdentifierEdit->setFocus();
        break;
    case FriendsFilterTab::Requests:
        if (_contacts) {
            _contacts->refreshRequests();
        }
        _requestsTitleLabel->setText(
            QCoreApplication::translate("MeetingUI", "Friend Requests (%1)")
                .arg(_requestsModel ? _requestsModel->rowCount() : 0));
        _stack->setCurrentWidget(_requestsPage);
        break;
    case FriendsFilterTab::Blocked:
        _blockedTitleLabel->setText(
            QCoreApplication::translate("MeetingUI", "Blocked (%1)")
                .arg(_blockedProxy ? _blockedProxy->rowCount() : 0));
        _stack->setCurrentWidget(_blockedPage);
        break;
    case FriendsFilterTab::DirectMessage:
        _stack->setCurrentWidget(_dmChatPage);
        break;
    }

    emit activeTabOrThreadChanged(_currentTab, _activeDmThreadId);
}

void FriendsWorkspaceWidget::openDmThread(const QString &threadId) {
    if (threadId.isEmpty() || !_directMessages) {
        return;
    }
    const bool changed = _activeDmThreadId != threadId;
    _activeDmThreadId = threadId;
    if (changed) {
        _activeDmPeerUserId.clear();
        if (_dmComposer) _dmComposer->resetConversation();
    }
    _currentTab = FriendsFilterTab::DirectMessage;
    _directMessages->setActiveThread(threadId, true);
    _directMessages->markThreadReadLocal(threadId);
    syncDmConversation();
    _stack->setCurrentWidget(_dmChatPage);
    _dmComposer->focusInput();
    emit activeTabOrThreadChanged(_currentTab, _activeDmThreadId);
}

void FriendsWorkspaceWidget::openDmWithPeer(const QString &peerUserId) {
    if (peerUserId.isEmpty() || !_directMessages) {
        return;
    }
    if (const auto existing = _directMessages->findThreadByPeer(peerUserId)) {
        openDmThread(existing->threadId);
        return;
    }
    QPointer<FriendsWorkspaceWidget> self(this);
    _directMessages->openThreadWithPeer(
        peerUserId,
        true,
        [self](bool ok, const OpenMeeting::DmThread &thread, const OpenMeeting::HttpError &) {
            if (self && ok && !thread.threadId.isEmpty()) {
                self->openDmThread(thread.threadId);
            }
        });
}

void FriendsWorkspaceWidget::syncContactsAndPresence() {
    if (!_contacts) {
        return;
    }
    _directoryModel->setContacts(_contacts->contacts(), _presence);

    const auto &session = OpenMeeting::SessionManager::instance();
    _requestsModel->setRequests(_contacts->requests(), session.userId());
    _dmMessageModel->setSelfUserId(session.userId());

    const QString selfNick = session.nickname().trimmed().isEmpty()
        ? session.userId()
        : session.nickname().trimmed();
    const QString selfAcc = (_contacts->selfProfile() && !_contacts->selfProfile()->account.isEmpty())
        ? _contacts->selfProfile()->account
        : session.savedAccount();
    _addFriendSelfHintLabel->setText(
        QCoreApplication::translate("MeetingUI", "Your Account ID: %1#%2 (Friends can enter your account or user ID to add you)")
            .arg(selfNick, selfAcc));

    if (_currentTab != FriendsFilterTab::DirectMessage &&
        _currentTab != FriendsFilterTab::AddFriend) {
        showFilterTab(_currentTab);
    }
}

void FriendsWorkspaceWidget::syncDmConversation() {
    if (!_directMessages || _activeDmThreadId.isEmpty()) {
        return;
    }
    const auto threadOpt = _directMessages->findThread(_activeDmThreadId);
    if (threadOpt) {
        _activeDmPeerUserId = threadOpt->peerUserId;
        _dmPeerTitleLabel->setText(threadOpt->displayName());
        const bool showBadge = threadOpt->isSystem || !threadOpt->systemBadge.trimmed().isEmpty();
        _dmPeerBadgeLabel->setVisible(showBadge);
        if (showBadge) {
            _dmPeerBadgeLabel->setText(threadOpt->systemBadge.trimmed().isEmpty()
                ? QCoreApplication::translate("MeetingUI", "Official")
                : threadOpt->systemBadge);
        }
        const bool allowCall = !threadOpt->isSystem && !_activeDmPeerUserId.isEmpty();
        _dmAudioCallBtn->setVisible(allowCall);
        _dmVideoCallBtn->setVisible(allowCall);
        _dmComposer->setPlaceholderText(
            QCoreApplication::translate("MeetingUI", "Message %1 — Enter to send...").arg(threadOpt->displayName()));
    }

    auto *sb = _dmMessageListView->verticalScrollBar();
    const bool nearBottom = !sb || (sb->maximum() - sb->value() <= 48);
    _dmMessageModel->setDmMessages(_directMessages->messagesForThread(_activeDmThreadId));
    if (nearBottom) {
        _dmMessageListView->scrollToBottom();
    }
}

void FriendsWorkspaceWidget::showFriendActionMenu(
        const QString &userId,
        const QString &displayName,
        bool isIntimate,
        const QPoint &globalPos) {
    if (userId.isEmpty()) return;
    const QPointer<QWidget> prevFocus = window() ? window()->focusWidget() : QApplication::focusWidget();
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose, true);
    AppTheme::styleMenu(
        *menu,
        AppTheme::effectiveTheme() == AppTheme::Theme::Dark
            ? AppTheme::Tone::Dark
            : AppTheme::Tone::Light);

    auto *dmAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Direct Message"));
    connect(dmAct, &QAction::triggered, this, [this, userId] { openDmWithPeer(userId); });

    auto *audioAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Start 1v1 Voice Call"));
    connect(audioAct, &QAction::triggered, this, [this, userId] {
        if (_callInvite) _callInvite->startDirectCall(userId, OpenMeeting::CallMediaType::Audio);
    });

    auto *videoAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Start 1v1 Video Call"));
    connect(videoAct, &QAction::triggered, this, [this, userId] {
        if (_callInvite) _callInvite->startDirectCall(userId, OpenMeeting::CallMediaType::Video);
    });

    auto *pullVoiceAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Invite to Active Voice Channel"));
    connect(pullVoiceAct, &QAction::triggered, this, [this, userId, displayName] {
        handleInviteFriendToCurrentVoice(userId, displayName);
    });

    menu->addSeparator();

    auto *intimateAct = menu->addAction(isIntimate
        ? QCoreApplication::translate("MeetingUI", "Remove Close Friend")
        : QCoreApplication::translate("MeetingUI", "Mark as Close Friend"));
    connect(intimateAct, &QAction::triggered, this, [this, userId, isIntimate] {
        if (!_contacts) return;
        OpenMeeting::UpsertContactRelationRequest req;
        req.targetUserId = userId;
        req.isIntimate = !isIntimate;
        _contacts->upsertRelation(req);
    });

    auto *blockAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Block User"));
    connect(blockAct, &QAction::triggered, this, [this, userId] {
        if (!_contacts) return;
        OpenMeeting::UpsertContactRelationRequest req;
        req.targetUserId = userId;
        req.isBlocked = true;
        _contacts->upsertRelation(req);
    });

    auto *removeAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Remove Friend"));
    connect(removeAct, &QAction::triggered, this, [this, userId, displayName, prevFocus] {
        if (!_contacts) return;
        const QString body = QCoreApplication::translate("MeetingUI", "Are you sure you want to remove friend \"%1\"?").arg(displayName);
        auto *box = new QMessageBox(
            QMessageBox::Question,
            QCoreApplication::translate("MeetingUI", "Remove Friend"),
            body,
            QMessageBox::NoButton,
            window());
        box->setAttribute(Qt::WA_DeleteOnClose, true);
        box->setWindowModality(Qt::WindowModal);
        box->setTextFormat(Qt::PlainText);
        box->setAccessibleName(body);
        box->setAccessibleDescription(body);
        AppTheme::setTone(
            *box,
            AppTheme::effectiveTheme() == AppTheme::Theme::Dark
                ? AppTheme::Tone::Dark
                : AppTheme::Tone::Light);
        auto *cancelBtn = box->addButton(QCoreApplication::translate("MeetingUI", "Cancel"), QMessageBox::RejectRole);
        auto *delBtn = box->addButton(QCoreApplication::translate("MeetingUI", "Remove"), QMessageBox::DestructiveRole);
        box->setDefaultButton(cancelBtn);
        box->setEscapeButton(cancelBtn);
        ChannelUi::registerTrackedModal(box);
        QPointer<FriendsWorkspaceWidget> self(this);
        QPointer<QMessageBox> boxGuard(box);
        connect(box, &QMessageBox::finished, this, [self, boxGuard, delBtn, userId, prevFocus](int) {
            if (self && boxGuard && boxGuard->clickedButton() == delBtn && self->_contacts) {
                self->_contacts->removeRelation(userId);
            }
            if (prevFocus && prevFocus->isVisible() && prevFocus->isEnabled()) {
                prevFocus->setFocus(Qt::OtherFocusReason);
            }
        });
        box->open();
    });

    menu->popup(globalPos);
}

void FriendsWorkspaceWidget::showDmMessageContextMenu(
        const UnifiedChatMessage &msg,
        const QPoint &globalPos) {
    if (msg.messageId.isEmpty() || msg.isDateDivider || msg.deleted) {
        return;
    }
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose, true);
    AppTheme::styleMenu(
        *menu,
        AppTheme::effectiveTheme() == AppTheme::Theme::Dark
            ? AppTheme::Tone::Dark
            : AppTheme::Tone::Light);

    const QString msgId = msg.messageId;
    const QString sender = msg.senderNickname;
    const QString kind = msg.kind;
    const QString content = msg.content;
    const QString imageUrl = msg.imageUrl.trimmed();
    const QString invGuildId = msg.inviteGuildId;
    const QString invChannelId = msg.inviteChannelId;
    QString preview = content;
    if (preview.isEmpty()) {
        if (kind == QStringLiteral("image")) {
            preview = QCoreApplication::translate("MeetingUI", "[Image]");
        } else if (kind == QStringLiteral("sticker")) {
            preview = QCoreApplication::translate("MeetingUI", "[Sticker]");
        } else if (kind == QStringLiteral("voice_invite")) {
            preview = QCoreApplication::translate("MeetingUI", "[Voice Invite]");
        }
    }

    auto *replyAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Reply"));
    connect(replyAct, &QAction::triggered, this, [this, msgId, sender, preview] {
        if (_dmComposer) {
            _dmComposer->setReplyContext(msgId, sender, preview);
            _dmComposer->focusInput();
        }
    });

    if (kind == QStringLiteral("image") && !imageUrl.isEmpty()) {
        auto *viewImgAct = menu->addAction(QCoreApplication::translate("MeetingUI", "View Image"));
        connect(viewImgAct, &QAction::triggered, this, [this, imageUrl, sender] {
            showChatImageLightboxDialog(window(), imageUrl, sender);
        });
    } else if (kind == QStringLiteral("voice_invite") &&
               !invGuildId.isEmpty() && !invChannelId.isEmpty()) {
        auto *joinVoiceAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Join Voice Channel"));
        connect(joinVoiceAct, &QAction::triggered, this, [this, invGuildId, invChannelId] {
            emit joinVoiceInviteRequested(invGuildId, invChannelId);
        });
    }

    const QString copyPayload = !content.isEmpty() ? content : imageUrl;
    auto *copyAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Copy Message Text"));
    copyAct->setEnabled(!copyPayload.isEmpty());
    connect(copyAct, &QAction::triggered, this, [copyPayload] {
        if (!copyPayload.isEmpty()) {
            if (auto *cb = QGuiApplication::clipboard()) {
                cb->setText(copyPayload);
            }
        }
    });

    menu->popup(globalPos);
}

void FriendsWorkspaceWidget::handleInviteFriendToCurrentVoice(
        const QString &userId,
        const QString &displayName) {
    if (!_directMessages || userId.isEmpty()) {
        return;
    }
    if (!_voiceSession || !_voiceSession->isInVoiceChannel()) {
        ChannelUi::showThemedNoticeBox(
            this,
            QMessageBox::Information,
            QCoreApplication::translate("MeetingUI", "Invite to Voice Channel"),
            QCoreApplication::translate("MeetingUI", "You are not currently in any voice channel. Double-click a server voice channel to join before inviting friends."),
            QStringLiteral("channelInviteFriendToVoiceNotice"));
        return;
    }
    const QString gId = _voiceSession->activeGuildId();
    const QString cId = _voiceSession->activeChannelId();
    const QString cName = _voiceSession->activeChannelName();

    QPointer<FriendsWorkspaceWidget> self(this);
    _directMessages->openThreadWithPeer(
        userId,
        true,
        [self, gId, cId, cName, displayName](bool ok, const OpenMeeting::DmThread &thread, const OpenMeeting::HttpError &) {
            if (!self || !ok || thread.threadId.isEmpty()) return;
            self->_directMessages->sendVoiceInvite(thread.threadId, gId, cId, cName);
            self->openDmThread(thread.threadId);
        });
}

void FriendsWorkspaceWidget::handleSendAddFriendRequest() {
    if (!_contacts || !_addFriendIdentifierEdit) {
        return;
    }
    const QString raw = _addFriendIdentifierEdit->text().trimmed();
    if (raw.isEmpty()) {
        return;
    }
    const int hashPos = raw.indexOf(QLatin1Char('#'));
    const QString identifier = hashPos > 0 ? raw.mid(hashPos + 1).trimmed() : raw;
    const QString greeting = _addFriendGreetingEdit->text().trimmed();

    _addFriendStatusLabel->setText(QCoreApplication::translate("MeetingUI", "Searching for user..."));
    _addFriendSubmitBtn->setEnabled(false);

    QPointer<FriendsWorkspaceWidget> self(this);
    _contacts->lookupContactRequestRecipient(
        identifier,
        [self, greeting](bool ok, const std::optional<OpenMeeting::UserProfile> &prof, const OpenMeeting::HttpError &err) {
            if (!self) return;
            if (!ok || !prof.has_value() || prof->userId.isEmpty()) {
                self->_addFriendSubmitBtn->setEnabled(true);
                self->_addFriendStatusLabel->setText(
                    err.message.isEmpty()
                        ? QCoreApplication::translate("MeetingUI", "No matching user found. Please check the account or user ID.")
                        : err.message);
                return;
            }
            const QString targetName = prof->displayName();
            self->_contacts->sendContactRequest(
                prof->userId,
                greeting,
                [self, targetName](bool sentOk, const OpenMeeting::SendContactRequestResponse &resp, const OpenMeeting::HttpError &sendErr) {
                    if (!self) return;
                    self->_addFriendSubmitBtn->setEnabled(true);
                    if (!sentOk) {
                        self->_addFriendStatusLabel->setText(
                            sendErr.message.isEmpty()
                                ? QCoreApplication::translate("MeetingUI", "Failed to send friend request.")
                                : sendErr.message);
                        return;
                    }
                    self->_addFriendIdentifierEdit->clear();
                    self->_addFriendGreetingEdit->clear();
                    self->_addFriendStatusLabel->setText(
                        resp.autoAccepted
                            ? QCoreApplication::translate("MeetingUI", "You are now friends with \"%1\"!").arg(targetName)
                            : QCoreApplication::translate("MeetingUI", "Friend request sent to \"%1\".").arg(targetName));
                });
        });
}

bool FriendsWorkspaceWidget::eventFilter(QObject *watched, QEvent *event) {
    if (!event || event->type() != QEvent::KeyPress) {
        return QWidget::eventFilter(watched, event);
    }
    auto *ke = static_cast<QKeyEvent *>(event);
    if (ke->isAutoRepeat()) {
        return QWidget::eventFilter(watched, event);
    }
    const bool isActivate = (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter || ke->key() == Qt::Key_Space);
    const bool isMenu = (ke->key() == Qt::Key_Menu ||
        (ke->key() == Qt::Key_F10 && (ke->modifiers() & Qt::ShiftModifier)));
    if (!isActivate && !isMenu) {
        return QWidget::eventFilter(watched, event);
    }

    if (watched == _directoryListView && _directoryListView && _directoryProxy) {
        QModelIndex idx = _directoryListView->currentIndex();
        if (!idx.isValid() && _directoryProxy->rowCount() > 0) {
            idx = _directoryProxy->index(0, 0);
            _directoryListView->setCurrentIndex(idx);
        }
        if (idx.isValid()) {
            const QString userId = idx.data(FriendUserIdRole).toString();
            const QString name = idx.data(FriendDisplayNameRole).toString();
            const bool intimate = idx.data(FriendIsIntimateRole).toBool();
            if (isMenu) {
                const QRect vr = _directoryListView->visualRect(idx);
                const QPoint globalPos = _directoryListView->viewport()->mapToGlobal(
                    vr.isValid() ? vr.center() : _directoryListView->viewport()->rect().center());
                showFriendActionMenu(userId, name, intimate, globalPos);
            } else {
                openDmWithPeer(userId);
            }
            return true;
        }
    } else if (watched == _blockedListView && _blockedListView && _blockedProxy && isActivate) {
        QModelIndex idx = _blockedListView->currentIndex();
        if (!idx.isValid() && _blockedProxy->rowCount() > 0) {
            idx = _blockedProxy->index(0, 0);
            _blockedListView->setCurrentIndex(idx);
        }
        if (idx.isValid() && _contacts) {
            const QString userId = idx.data(FriendUserIdRole).toString();
            if (!userId.isEmpty()) {
                OpenMeeting::UpsertContactRelationRequest req;
                req.targetUserId = userId;
                req.isBlocked = false;
                _contacts->upsertRelation(req);
                return true;
            }
        }
    } else if (watched == _requestsListView && _requestsListView && _requestsModel) {
        QModelIndex idx = _requestsListView->currentIndex();
        if (!idx.isValid() && _requestsModel->rowCount() > 0) {
            idx = _requestsModel->index(0, 0);
            _requestsListView->setCurrentIndex(idx);
        }
        if (idx.isValid() && _contacts) {
            const bool incoming = idx.data(RequestIncomingRole).toBool();
            const auto status = static_cast<OpenMeeting::ContactRequestStatus>(
                idx.data(RequestStatusRole).toInt());
            const QString requestId = idx.data(RequestIdRole).toString();
            if (incoming && status == OpenMeeting::ContactRequestStatus::Pending && !requestId.isEmpty()) {
                if (isMenu) {
                    const QRect vr = _requestsListView->visualRect(idx);
                    const QPoint globalPos = _requestsListView->viewport()->mapToGlobal(
                        vr.isValid() ? vr.center() : _requestsListView->viewport()->rect().center());
                    auto *menu = new QMenu(this);
                    menu->setAttribute(Qt::WA_DeleteOnClose, true);
                    AppTheme::styleMenu(
                        *menu,
                        AppTheme::effectiveTheme() == AppTheme::Theme::Dark
                            ? AppTheme::Tone::Dark
                            : AppTheme::Tone::Light);
                    auto *acceptAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Accept"));
                    connect(acceptAct, &QAction::triggered, this, [this, requestId] {
                        if (_contacts) _contacts->handleContactRequest(requestId, true);
                    });
                    auto *declineAct = menu->addAction(QCoreApplication::translate("MeetingUI", "Decline"));
                    connect(declineAct, &QAction::triggered, this, [this, requestId] {
                        if (_contacts) _contacts->handleContactRequest(requestId, false);
                    });
                    menu->popup(globalPos);
                } else {
                    _contacts->handleContactRequest(requestId, true);
                }
                return true;
            }
        }
    } else if (watched == _dmMessageListView && _dmMessageListView && _dmMessageModel && isMenu) {
        QModelIndex idx = _dmMessageListView->currentIndex();
        if (!idx.isValid() && _dmMessageModel->rowCount() > 0) {
            for (int r = _dmMessageModel->rowCount() - 1; r >= 0; --r) {
                const UnifiedChatMessage *cand = _dmMessageModel->itemAt(r);
                if (cand && !cand->isDateDivider &&
                    cand->kind != QStringLiteral("system") && !cand->deleted) {
                    idx = _dmMessageModel->index(r, 0);
                    _dmMessageListView->setCurrentIndex(idx);
                    break;
                }
            }
        }
        if (idx.isValid()) {
            const UnifiedChatMessage *msg = _dmMessageModel->itemAt(idx.row());
            if (msg && !msg->isDateDivider &&
                msg->kind != QStringLiteral("system") && !msg->deleted) {
                const QRect vr = _dmMessageListView->visualRect(idx);
                const QPoint globalPos = _dmMessageListView->viewport()->mapToGlobal(
                    vr.isValid() ? vr.center() : _dmMessageListView->viewport()->rect().center());
                showDmMessageContextMenu(*msg, globalPos);
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void FriendsWorkspaceWidget::refreshTheme() {
    const auto pal = ChannelUi::resolvePalette();
    const qreal dpr = devicePixelRatioF();

    setStyleSheet(QStringLiteral("QWidget#channelFriendsWorkspaceWidget { background: %1; }")
        .arg(ChannelUi::qss(pal.workspaceBg)));

    auto styleTitle = [&](QLabel *lbl) {
        if (lbl) {
            lbl->setStyleSheet(QStringLiteral("color: %1; background: transparent;").arg(pal.textPrimary.name()));
        }
    };
    styleTitle(_directoryTitleLabel);
    styleTitle(_addFriendTitleLabel);
    styleTitle(_requestsTitleLabel);
    styleTitle(_blockedTitleLabel);
    styleTitle(_dmPeerTitleLabel);

    if (_addFriendSelfHintLabel) {
        _addFriendSelfHintLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent;").arg(pal.textSecondary.name()));
    }
    if (_addFriendStatusLabel) {
        _addFriendStatusLabel->setStyleSheet(
            QStringLiteral("color: %1; background: transparent;").arg(pal.lime.name()));
    }

    const QString editQss = QStringLiteral(
        "QLineEdit { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 0 10px; }")
        .arg(ChannelUi::qss(pal.inputBg), pal.textPrimary.name(), ChannelUi::qss(pal.border));
    if (_directorySearchEdit) _directorySearchEdit->setStyleSheet(editQss);
    if (_addFriendIdentifierEdit) _addFriendIdentifierEdit->setStyleSheet(editQss);
    if (_addFriendGreetingEdit) _addFriendGreetingEdit->setStyleSheet(editQss);

    if (_addFriendSubmitBtn) {
        _addFriendSubmitBtn->setFont(ChannelUi::pixelFont(13, QFont::Bold));
        _addFriendSubmitBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: none; border-radius: 8px; padding: 0 16px; }"
            "QPushButton:hover { background: %3; }")
            .arg(pal.lime.name(), pal.limeInk.name(), pal.limeHover.name()));
    }

    if (_dmPeerBadgeLabel) {
        _dmPeerBadgeLabel->setStyleSheet(QStringLiteral(
            "background: %1; color: %2; border-radius: 5px;")
            .arg(ChannelUi::qss(pal.accentSoft), pal.accent.name()));
    }

    auto styleCallBtn = [&](QPushButton *btn, ChannelUi::Glyph glyph) {
        if (!btn) return;
        btn->setFont(ChannelUi::pixelFont(12, QFont::Medium));
        btn->setIcon(QIcon(_icons.pixmap(glyph, 13, pal.textPrimary, dpr)));
        btn->setStyleSheet(QStringLiteral(
            "QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 0 10px; }"
            "QPushButton:hover { background: %4; }")
            .arg(ChannelUi::qss(pal.cardBg), pal.textPrimary.name(), ChannelUi::qss(pal.border), ChannelUi::qss(pal.hoverBg)));
    };
    styleCallBtn(_dmAudioCallBtn, ChannelUi::Glyph::PhoneCall);
    styleCallBtn(_dmVideoCallBtn, ChannelUi::Glyph::VideoCall);

    if (_dmComposer) _dmComposer->refreshTheme();
    if (_directoryListView) _directoryListView->viewport()->update();
    if (_requestsListView) _requestsListView->viewport()->update();
    if (_blockedListView) _blockedListView->viewport()->update();
    if (_dmMessageListView) _dmMessageListView->viewport()->update();
    update();
}

void FriendsWorkspaceWidget::retranslateUi() {
    setAccessibleName(QCoreApplication::translate("MeetingUI", "Friends and Direct Messages Workspace"));
    if (_directorySearchEdit) {
        _directorySearchEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Search friends by name or account..."));
        _directorySearchEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Search Friends"));
    }
    if (_directoryListView) {
        _directoryListView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Friends Directory List"));
    }
    if (_addFriendTitleLabel) {
        _addFriendTitleLabel->setText(QCoreApplication::translate("MeetingUI", "Add Friend"));
    }
    if (_addFriendIdentifierEdit) {
        _addFriendIdentifierEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Enter account or user ID (e.g. 10001)"));
        _addFriendIdentifierEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Enter Friend Account or User ID"));
    }
    if (_addFriendGreetingEdit) {
        _addFriendGreetingEdit->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Verification greeting (optional)"));
        _addFriendGreetingEdit->setAccessibleName(QCoreApplication::translate("MeetingUI", "Friend Request Greeting"));
    }
    if (_addFriendSubmitBtn) {
        _addFriendSubmitBtn->setText(QCoreApplication::translate("MeetingUI", "Send Friend Request"));
        _addFriendSubmitBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Send Friend Request"));
    }
    if (_requestsListView) {
        _requestsListView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Pending Friend Requests List"));
    }
    if (_blockedListView) {
        _blockedListView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Blocked Users List"));
    }
    if (_dmAudioCallBtn) {
        _dmAudioCallBtn->setText(QCoreApplication::translate("MeetingUI", " Voice Call"));
        _dmAudioCallBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Start 1v1 Voice Call"));
    }
    if (_dmVideoCallBtn) {
        _dmVideoCallBtn->setText(QCoreApplication::translate("MeetingUI", " Video Call"));
        _dmVideoCallBtn->setAccessibleName(QCoreApplication::translate("MeetingUI", "Start 1v1 Video Call"));
    }
    if (_dmMessageListView) {
        _dmMessageListView->setAccessibleName(QCoreApplication::translate("MeetingUI", "Direct Message History"));
    }
    if (_dmComposer) {
        _dmComposer->retranslateUi();
    }
}

} // namespace MeetingUI
