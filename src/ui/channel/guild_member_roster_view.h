// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/guild_types.h"
#include "src/ui/channel/channel_ui_palette.h"

#include <QtCore/QAbstractListModel>
#include <QtCore/QPoint>
#include <QtCore/QSet>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QWidget>

#include <vector>

namespace MeetingUI {

enum MemberRosterRole : int {
    RosterIsSectionHeaderRole = Qt::UserRole + 1,
    RosterSectionTitleRole,
    RosterUserIdRole,
    RosterDisplayNameRole,
    RosterAvatarUrlRole,
    RosterSignatureRole,
    RosterIsOwnerRole,
    RosterRoleNameRole,
    RosterRoleColorRole,
    RosterOnlineRole,
    RosterPresenceStatusRole,
    RosterActiveVoiceChannelIdRole,
    RosterActiveVoiceChannelNameRole,
    RosterScreenSharingRole,
    RosterSelfMutedRole,
    RosterSelfDeafenedRole,
    RosterLocallyMutedRole,
    RosterSpeakingRole,
};

class GuildMemberRosterModel final : public QAbstractListModel {
    Q_OBJECT
public:
    explicit GuildMemberRosterModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    void setMembers(const std::vector<OpenMeeting::GuildMember> &members,
                    const OpenMeeting::GuildSnapshot *guildSnapshot,
                    const QSet<QString> &speakingUserIds,
                    const QSet<QString> &locallyMutedUserIds);

private:
    struct Entry {
        bool isSectionHeader = false;
        QString sectionTitle;
        OpenMeeting::GuildMember member;
        bool speaking = false;
        bool locallyMuted = false;

        bool operator==(const Entry &) const = default;
    };

    std::vector<Entry> _entries;
};

class GuildMemberRosterDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit GuildMemberRosterDelegate(QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option, const QModelIndex &index) override;

signals:
    void memberContextMenuRequested(const QString &userId,
                                    const QString &displayName,
                                    const QString &activeVoiceChannelId,
                                    const QPoint &globalPos);

private:
    mutable ChannelUi::IconBank _icons;
};

// Fig.1 collapsible 218px right member roster column:
// Top quick team/invite card + Online / Offline grouped MVD QListView
// with real-time voice channel subtitle, live badge, and side-by-side mute+deafen icons.
class GuildMemberRosterView final : public QWidget {
    Q_OBJECT
public:
    static constexpr int kRosterWidth = 218;

    explicit GuildMemberRosterView(QWidget *parent = nullptr);

    GuildMemberRosterModel *model() const noexcept { return _model; }
    QListView *listView() const noexcept { return _listView; }

    void refreshTheme();
    void retranslateUi();

signals:
    void quickInviteCardClicked();
    void memberContextMenuRequested(const QString &userId,
                                    const QString &displayName,
                                    const QString &activeVoiceChannelId,
                                    const QPoint &globalPos);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    QPushButton *_quickTeamInviteBtn = nullptr;
    QListView *_listView = nullptr;
    GuildMemberRosterModel *_model = nullptr;
    GuildMemberRosterDelegate *_delegate = nullptr;
    ChannelUi::IconBank _icons;
};

} // namespace MeetingUI
