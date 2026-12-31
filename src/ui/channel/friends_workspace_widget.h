// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/contact_types.h"
#include "src/net/guild_types.h"
#include "src/ui/channel/channel_message_view.h"
#include "src/ui/channel/channel_ui_palette.h"
#include "src/ui/channel/friends_sidebar_panel.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QPoint>
#include <QtCore/QSortFilterProxyModel>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStackedWidget>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QWidget>

#include <vector>

namespace OpenMeeting {
class CallInviteController;
class ChannelVoiceSessionController;
class ContactCatalogController;
class DirectMessageController;
class PresenceWatchController;
} // namespace OpenMeeting

namespace MeetingUI {

class ContactRequestItemDelegate;
class ContactRequestListModel;

enum FriendDirectoryRole : int {
    FriendUserIdRole = Qt::UserRole + 1,
    FriendDisplayNameRole,
    FriendAccountRole,
    FriendSignatureRole,
    FriendIsIntimateRole,
    FriendIsBlockedRole,
    FriendPresenceStatusRole,
};

class FriendDirectoryModel final : public QAbstractListModel {
    Q_OBJECT
public:
    explicit FriendDirectoryModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    void setContacts(const std::vector<OpenMeeting::ContactRelation> &contacts,
                     const OpenMeeting::PresenceWatchController *presence);

private:
    struct Item {
        QString userId;
        QString displayName;
        QString account;
        QString signature;
        bool isIntimate = false;
        bool isBlocked = false;
        OpenMeeting::PresenceStatus presence = OpenMeeting::PresenceStatus::Offline;

        bool operator==(const Item &) const = default;
    };

    std::vector<Item> _items;
};

class FriendDirectoryProxyModel final : public QSortFilterProxyModel {
    Q_OBJECT
public:
    explicit FriendDirectoryProxyModel(QObject *parent = nullptr);

    void setFilterTab(FriendsFilterTab tab);
    void setSearchKeyword(const QString &keyword);
    FriendsFilterTab filterTab() const noexcept { return _tab; }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    FriendsFilterTab _tab = FriendsFilterTab::Online;
    QString _keyword;
};

class FriendDirectoryDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit FriendDirectoryDelegate(bool blockedMode, QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option, const QModelIndex &index) override;

signals:
    void dmClicked(const QString &userId);
    void pullToVoiceClicked(const QString &userId, const QString &displayName);
    void audioCallClicked(const QString &userId);
    void videoCallClicked(const QString &userId);
    void moreMenuClicked(const QString &userId,
                         const QString &displayName,
                         bool isIntimate,
                         const QPoint &globalPos);
    void unblockClicked(const QString &userId);

private:
    struct ButtonRects {
        QRect dmRect;
        QRect voiceInviteRect;
        QRect callRect;
        QRect moreRect;
        QRect unblockRect;
    };
    ButtonRects buttonRectsForRow(const QRect &cardRect) const;

    bool _blockedMode = false;
    mutable ChannelUi::IconBank _icons;
};

// Workspace View A: Friends Directory, Add Friend, Friend Requests, Blocked Users, and 1v1 DM Chat
class FriendsWorkspaceWidget final : public QWidget {
    Q_OBJECT
public:
    FriendsWorkspaceWidget(OpenMeeting::ContactCatalogController *contacts,
                           OpenMeeting::PresenceWatchController *presence,
                           OpenMeeting::DirectMessageController *directMessages,
                           OpenMeeting::CallInviteController *callInvite,
                           OpenMeeting::ChannelVoiceSessionController *voiceSession,
                           QWidget *parent = nullptr);

    void showFilterTab(FriendsFilterTab tab);
    void openDmThread(const QString &threadId);
    void openDmWithPeer(const QString &peerUserId);

    FriendsFilterTab currentTab() const noexcept { return _currentTab; }
    const QString &currentDmThreadId() const noexcept { return _activeDmThreadId; }

    void syncContactsAndPresence();
    void syncDmConversation();
    void refreshTheme();
    void retranslateUi();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    void activeTabOrThreadChanged(FriendsFilterTab tab, const QString &dmThreadId);
    void joinVoiceInviteRequested(const QString &guildId, const QString &channelId);

private:
    void showFriendActionMenu(const QString &userId,
                              const QString &displayName,
                              bool isIntimate,
                              const QPoint &globalPos);
    void showDmMessageContextMenu(const UnifiedChatMessage &msg, const QPoint &globalPos);
    void handleInviteFriendToCurrentVoice(const QString &userId, const QString &displayName);
    void handleSendAddFriendRequest();

    OpenMeeting::ContactCatalogController *_contacts = nullptr;
    OpenMeeting::PresenceWatchController *_presence = nullptr;
    OpenMeeting::DirectMessageController *_directMessages = nullptr;
    OpenMeeting::CallInviteController *_callInvite = nullptr;
    OpenMeeting::ChannelVoiceSessionController *_voiceSession = nullptr;

    FriendsFilterTab _currentTab = FriendsFilterTab::Online;
    QString _activeDmThreadId;
    QString _activeDmPeerUserId;

    QStackedWidget *_stack = nullptr;

    // Page 0: Directory (Online / All / Intimate)
    QWidget *_directoryPage = nullptr;
    QLabel *_directoryTitleLabel = nullptr;
    QLineEdit *_directorySearchEdit = nullptr;
    QListView *_directoryListView = nullptr;
    FriendDirectoryModel *_directoryModel = nullptr;
    FriendDirectoryProxyModel *_directoryProxy = nullptr;
    FriendDirectoryDelegate *_directoryDelegate = nullptr;

    // Page 1: Add Friend
    QWidget *_addFriendPage = nullptr;
    QLabel *_addFriendTitleLabel = nullptr;
    QLabel *_addFriendSelfHintLabel = nullptr;
    QLineEdit *_addFriendIdentifierEdit = nullptr;
    QLineEdit *_addFriendGreetingEdit = nullptr;
    QPushButton *_addFriendSubmitBtn = nullptr;
    QLabel *_addFriendStatusLabel = nullptr;

    // Page 2: Friend Requests (reuses ContactRequestListModel + ContactRequestItemDelegate)
    QWidget *_requestsPage = nullptr;
    QLabel *_requestsTitleLabel = nullptr;
    QListView *_requestsListView = nullptr;
    ContactRequestListModel *_requestsModel = nullptr;
    ContactRequestItemDelegate *_requestsDelegate = nullptr;

    // Page 3: Blocked Contacts
    QWidget *_blockedPage = nullptr;
    QLabel *_blockedTitleLabel = nullptr;
    QListView *_blockedListView = nullptr;
    FriendDirectoryProxyModel *_blockedProxy = nullptr;
    FriendDirectoryDelegate *_blockedDelegate = nullptr;

    // Page 4: 1v1 Direct Message Chat
    QWidget *_dmChatPage = nullptr;
    QLabel *_dmPeerTitleLabel = nullptr;
    QLabel *_dmPeerBadgeLabel = nullptr;
    QPushButton *_dmAudioCallBtn = nullptr;
    QPushButton *_dmVideoCallBtn = nullptr;
    QListView *_dmMessageListView = nullptr;
    ChannelMessageListModel *_dmMessageModel = nullptr;
    ChannelMessageItemDelegate *_dmMessageDelegate = nullptr;
    ChannelChatComposerWidget *_dmComposer = nullptr;

    ChannelUi::IconBank _icons;
};

} // namespace MeetingUI
