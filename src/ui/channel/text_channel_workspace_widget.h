// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/guild_types.h"
#include "src/ui/channel/channel_message_view.h"
#include "src/ui/channel/channel_ui_palette.h"
#include "src/ui/channel/guild_member_roster_view.h"

#include <QtCore/QPoint>
#include <QtCore/QPointer>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <QtWidgets/QFrame>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QListView>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QWidget>

namespace OpenMeeting {
class ChannelChatController;
class ChannelVoiceSessionController;
class GuildCatalogController;
} // namespace OpenMeeting

namespace MeetingUI {

// Workspace View B: Fig.1 Text Channel 3-Column Workspace
// Column 1: Center Text Chat (#channel header + collapsible search + MVD message list + composer)
// Column 2: Collapsible 218px GuildMemberRosterView (Online / Offline MVD)
// Column 3: Rightmost 42px Narrow Tool Rail (DND bell menu, Pinned MVD popup, Members toggle, Search toggle)
class TextChannelWorkspaceWidget final : public QWidget {
    Q_OBJECT
public:
    static constexpr int kRightToolRailWidth = 42;

    TextChannelWorkspaceWidget(OpenMeeting::GuildCatalogController *guildCatalog,
                               OpenMeeting::ChannelChatController *channelChat,
                               OpenMeeting::ChannelVoiceSessionController *voiceSession,
                               QWidget *parent = nullptr);
    ~TextChannelWorkspaceWidget() override;

    void setActiveTextChannel(const QString &guildId, const QString &channelId);
    void syncChannelHeaderAndMessages();
    void syncMemberRoster(const QSet<QString> &speakingUserIds,
                          const QSet<QString> &locallyMutedUserIds);

    void insertMentionIntoComposer(const QString &displayName, const QString &userId = {});
    void toggleSearchBar();

    void refreshTheme();
    void retranslateUi();

protected:
    void showEvent(QShowEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    void inviteToChannelRequested(const QString &guildId,
                                  const QString &channelId,
                                  const QString &channelName);
    void joinVoiceChannelRequested(const QString &guildId, const QString &channelId);
    void memberContextMenuRequested(const QString &guildId,
                                    const QString &userId,
                                    const QString &displayName,
                                    const QString &activeVoiceChannelId,
                                    const QPoint &globalPos);

private:
    void showChannelDndQuickMenu();
    void showPinnedMessagesPopover();
    void showMessageMoreMenu(const QString &messageId,
                             const QString &content,
                             bool pinned,
                             const QString &senderUserId,
                             const QPoint &globalPos);
    void triggerInChannelSearch();

    OpenMeeting::GuildCatalogController *_guildCatalog = nullptr;
    OpenMeeting::ChannelChatController *_channelChat = nullptr;
    OpenMeeting::ChannelVoiceSessionController *_voiceSession = nullptr;

    QString _guildId;
    QString _channelId;
    QString _channelName;
    bool _memberRosterVisible = true;
    bool _searchBarVisible = false;

    // Center Chat Column
    QLabel *_hashIconLabel = nullptr;
    QLabel *_channelTitleLabel = nullptr;
    QLabel *_channelDndBadgeLabel = nullptr;
    QLabel *_channelStarBadgeLabel = nullptr;
    QLabel *_channelTopicLabel = nullptr;
    QPushButton *_inviteBtn = nullptr;

    QWidget *_searchBar = nullptr;
    QLineEdit *_searchEdit = nullptr;
    QLabel *_searchCountLabel = nullptr;
    QPushButton *_closeSearchBtn = nullptr;
    QTimer _searchDebounceTimer;

    QListView *_messageListView = nullptr;
    ChannelMessageListModel *_messageModel = nullptr;
    ChannelMessageItemDelegate *_messageDelegate = nullptr;
    ChannelChatComposerWidget *_composer = nullptr;

    // Right-1 218px Member Roster
    GuildMemberRosterView *_memberRosterView = nullptr;

    // Rightmost 42px Tool Rail
    QWidget *_rightToolRail = nullptr;
    QPushButton *_railDndBtn = nullptr;
    QPushButton *_railPinsBtn = nullptr;
    QPushButton *_railMembersToggleBtn = nullptr;
    QPushButton *_railSearchToggleBtn = nullptr;

    QPointer<QFrame> _pinnedPopover;
    ChannelUi::IconBank _icons;
};

} // namespace MeetingUI
