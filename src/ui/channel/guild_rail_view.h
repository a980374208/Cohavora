// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/contact_types.h"
#include "src/net/guild_types.h"
#include "src/ui/channel/channel_ui_palette.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QPoint>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QWidget>

#include <vector>

namespace MeetingUI {

enum class GuildRailRowKind : int {
    FriendsEntry = 0,
    Divider = 1,
    Guild = 2,
    AddGuild = 3,
};

enum GuildRailDataRole : int {
    RailRowKindRole = Qt::UserRole + 1,
    RailGuildIdRole,
    RailNameRole,
    RailIconTextRole,
    RailIconColorRole,
    RailIconUrlRole,
    RailUnreadCountRole,
    RailIsActiveRole,
    RailIsMutedRole,
    RailHasActiveVoiceRole,
};

class GuildRailModel final : public QAbstractListModel {
    Q_OBJECT
public:
    explicit GuildRailModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    void setFriendsState(bool friendsActive, int aggregatedUnreadAndRequests);
    void setGuilds(const std::vector<OpenMeeting::GuildSnapshot> &guilds,
                   const QString &selectedGuildId,
                   bool friendsActive,
                   const QString &activeVoiceGuildId,
                   qint64 nowMs);
    void setActiveSelection(bool friendsActive, const QString &selectedGuildId);
    void setActiveVoiceGuildId(const QString &voiceGuildId);

private:
    struct GuildEntry {
        QString guildId;
        QString name;
        QString iconText;
        QString iconColor;
        QString iconUrl;
        int unreadCount = 0;
        bool muted = false;

        bool operator==(const GuildEntry &) const = default;
    };

    bool _friendsActive = true;
    int _friendsBadgeCount = 0;
    QString _selectedGuildId;
    QString _activeVoiceGuildId;
    std::vector<GuildEntry> _guilds;
};

class GuildRailDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit GuildRailDelegate(QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option, const QModelIndex &index) override;

signals:
    void friendsClicked();
    void guildClicked(const QString &guildId);
    void addGuildClicked();

private:
    mutable ChannelUi::IconBank _icons;
};

class GuildSelfAvatarButton final : public QPushButton {
    Q_OBJECT
public:
    explicit GuildSelfAvatarButton(QWidget *parent = nullptr);

    void setUserState(const QString &userId,
                      const QString &displayName,
                      OpenMeeting::PresenceStatus status,
                      bool speaking);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString _userId;
    QString _displayName;
    OpenMeeting::PresenceStatus _status = OpenMeeting::PresenceStatus::Online;
    bool _speaking = false;
};

// Left-1 60px vertical navigation rail:
// Row 0: Friends / Direct Messages entry
// Row 1: 1px horizontal divider
// Rows 2..N+1: Joined guilds
// Last Row: '+' Create / Join Guild
// Bottom fixed dock: 38x38 current user avatar + online/away dot
class GuildRailView final : public QWidget {
    Q_OBJECT
public:
    static constexpr int kRailWidth = 60;

    explicit GuildRailView(QWidget *parent = nullptr);

    GuildRailModel *model() const noexcept { return _model; }
    QListView *listView() const noexcept { return _listView; }
    GuildSelfAvatarButton *selfAvatarButton() const noexcept { return _selfAvatarBtn; }

    void refreshTheme();
    void retranslateUi();

signals:
    void friendsSelected();
    void guildSelected(const QString &guildId);
    void guildContextMenuRequested(const QString &guildId, const QPoint &globalPos);
    void createOrJoinGuildRequested();
    void selfAccountMenuRequested(const QPoint &globalAnchor);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    QListView *_listView = nullptr;
    GuildRailModel *_model = nullptr;
    GuildRailDelegate *_delegate = nullptr;
    GuildSelfAvatarButton *_selfAvatarBtn = nullptr;
};

} // namespace MeetingUI
