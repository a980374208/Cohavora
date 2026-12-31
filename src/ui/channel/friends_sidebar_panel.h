// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/guild_types.h"
#include "src/ui/channel/channel_ui_palette.h"

#include <QtCore/QAbstractListModel>
#include <QtWidgets/QLabel>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QWidget>

#include <array>
#include <vector>

namespace MeetingUI {

enum class FriendsFilterTab : int {
    Online = 0,
    All = 1,
    Intimate = 2,
    Requests = 3,
    Blocked = 4,
    AddFriend = 5,
    DirectMessage = 6,
};

enum FriendsFilterRole : int {
    FilterTabKindRole = Qt::UserRole + 1,
    FilterCountRole,
    FilterIsBadgeAlertRole,
    FilterIsActiveRole,
};

class FriendsFilterListModel final : public QAbstractListModel {
    Q_OBJECT
public:
    explicit FriendsFilterListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    void setCounts(int onlineCount,
                   int allCount,
                   int intimateCount,
                   int pendingRequestsCount,
                   int blockedCount);
    void setActiveTab(FriendsFilterTab tab);
    FriendsFilterTab activeTab() const noexcept { return _activeTab; }

private:
    std::array<int, 5> _counts{0, 0, 0, 0, 0};
    FriendsFilterTab _activeTab = FriendsFilterTab::Online;
};

class FriendsFilterItemDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit FriendsFilterItemDelegate(QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option, const QModelIndex &index) override;

signals:
    void tabClicked(FriendsFilterTab tab);

private:
    mutable ChannelUi::IconBank _icons;
};

enum DmThreadRole : int {
    DmThreadIdRole = Qt::UserRole + 1,
    DmPeerUserIdRole,
    DmDisplayNameRole,
    DmIsSystemRole,
    DmSystemBadgeRole,
    DmOnlineRole,
    DmLastPreviewRole,
    DmUnreadCountRole,
    DmIsSelectedRole,
};

class DmThreadListModel final : public QAbstractListModel {
    Q_OBJECT
public:
    explicit DmThreadListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    void setThreads(const std::vector<OpenMeeting::DmThread> &threads,
                    const QString &selectedThreadId);
    void setSelectedThreadId(const QString &selectedThreadId);
    const QString &selectedThreadId() const noexcept { return _selectedThreadId; }

private:
    std::vector<OpenMeeting::DmThread> _threads;
    QString _selectedThreadId;
};

class DmThreadItemDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit DmThreadItemDelegate(QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option, const QModelIndex &index) override;

signals:
    void threadClicked(const QString &threadId);

private:
    mutable ChannelUi::IconBank _icons;
};

// Left-2 upper panel when Friends / DM scope is active:
// Header (Nickname#Account + Quick Switcher Ctrl+K) + Friends 5-row filter MVD + DM Threads MVD
class FriendsSidebarPanel final : public QWidget {
    Q_OBJECT
public:
    explicit FriendsSidebarPanel(QWidget *parent = nullptr);

    void setSelfIdentityText(const QString &nickname, const QString &accountTag);
    void setFriendFilterCounts(int onlineCount,
                               int allCount,
                               int intimateCount,
                               int pendingRequestsCount,
                               int blockedCount);
    void setActiveTab(FriendsFilterTab tab);
    void setDmThreads(const std::vector<OpenMeeting::DmThread> &threads,
                      const QString &selectedThreadId);

    void refreshTheme();
    void retranslateUi();

signals:
    void filterTabSelected(FriendsFilterTab tab);
    void addFriendRequested();
    void newDmRequested();
    void dmThreadSelected(const QString &threadId);
    void quickSwitcherRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QLabel *_selfNameLabel = nullptr;
    QLabel *_selfTagLabel = nullptr;
    QPushButton *_quickSearchBtn = nullptr;

    QLabel *_friendsTitleLabel = nullptr;
    QPushButton *_addFriendBtn = nullptr;
    QListView *_filterListView = nullptr;
    FriendsFilterListModel *_filterModel = nullptr;
    FriendsFilterItemDelegate *_filterDelegate = nullptr;

    QLabel *_dmTitleLabel = nullptr;
    QPushButton *_newDmBtn = nullptr;
    QListView *_dmListView = nullptr;
    DmThreadListModel *_dmModel = nullptr;
    DmThreadItemDelegate *_dmDelegate = nullptr;

    ChannelUi::IconBank _icons;
};

} // namespace MeetingUI
