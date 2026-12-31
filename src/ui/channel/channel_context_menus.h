// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QPoint>
#include <QtCore/QString>
#include <QtWidgets/QWidget>

#include <functional>

class QMenu;

namespace OpenMeeting {
class CallInviteController;
class ChannelChatController;
class ChannelVoiceSessionController;
class ContactCatalogController;
class DirectMessageController;
class GuildCatalogController;
} // namespace OpenMeeting

namespace MeetingUI {

struct ChannelMenuCallbacks {
    std::function<void(const QString &guildId, const QString &channelId, const QString &channelName)> openInviteDialog;
    std::function<void(const QString &guildId, int initialTab)> openGuildSettingsDialog;
    std::function<void(const QString &guildId, const QString &kind, const QString &parentCategoryId)> openCreateChannelDialog;
    std::function<void(const QString &guildId)> openCreateCategoryDialog;
    std::function<void(const QString &guildId)> openEditGuildNicknameDialog;
    std::function<void(const QString &guildId, const QString &channelId)> openEditChannelDialog;
    std::function<void(const QString &guildId, const QString &channelId, int initialTab)> openEditChannelSettingsTab;
    std::function<void(const QString &guildId, const QString &voiceChannelId)> joinVoiceChannel;
    std::function<void(const QString &guildId, const QString &voiceChannelId, const QString &userId)> watchMemberStream;
    std::function<void(const QString &guildId)> selectGuild;
    std::function<void()> collapseAllCategories;
    std::function<void()> expandAllCategories;
    std::function<void(const QString &categoryId, bool expanded)> setCategoryExpanded;
    std::function<bool(const QString &guildId)> isHideMutedChannels;
    std::function<void(const QString &guildId, bool hide)> setHideMutedChannels;
    std::function<bool(const QString &channelId)> isVoiceChannelCollapsed;
    std::function<void(const QString &guildId, const QString &channelId, bool collapsed)> setVoiceChannelCollapsed;
    std::function<void()> locateMyActiveVoice;
    std::function<void(const QString &userId, const QString &cleanDisplayName)> mentionMemberInActiveChat;
    std::function<void(const QString &peerUserId)> openDirectMessageWithPeer;
};

class ChannelContextMenus final {
public:
    static void populateDndMenu(
        QMenu *dndMenu,
        bool currentlyMuted,
        std::function<void(int)> applyMinutes);

    static void popupMessageMoreMenu(
        QWidget *parent,
        const QPoint &globalPos,
        const QString &guildId,
        const QString &channelId,
        const QString &messageId,
        const QString &content,
        bool pinned,
        const QString &senderUserId,
        OpenMeeting::GuildCatalogController *guildCatalog,
        OpenMeeting::ChannelChatController *channelChat);

    // Top-left server header dropdown menu (Fig.1 owner vs Fig.3 non-owner)
    static void popupServerHeaderMenu(
        QWidget *parent,
        const QPoint &globalPos,
        const QString &guildId,
        OpenMeeting::GuildCatalogController *guildCatalog,
        const ChannelMenuCallbacks &callbacks);

    // Far-left server rail right-click context menu (Fig.8 owner vs Fig.9 non-owner)
    static void popupServerRailMenu(
        QWidget *parent,
        const QPoint &globalPos,
        const QString &guildId,
        OpenMeeting::GuildCatalogController *guildCatalog,
        const ChannelMenuCallbacks &callbacks);

    static void popupServerMenu(
        QWidget *parent,
        const QPoint &globalPos,
        const QString &guildId,
        OpenMeeting::GuildCatalogController *guildCatalog,
        const ChannelMenuCallbacks &callbacks);

    static void popupCategoryMenu(
        QWidget *parent,
        const QPoint &globalPos,
        const QString &guildId,
        const QString &categoryId,
        bool isBuiltin,
        bool isExpanded,
        OpenMeeting::GuildCatalogController *guildCatalog,
        const ChannelMenuCallbacks &callbacks);

    static void popupChannelMenu(
        QWidget *parent,
        const QPoint &globalPos,
        const QString &guildId,
        const QString &channelId,
        bool isVoiceChannel,
        OpenMeeting::GuildCatalogController *guildCatalog,
        OpenMeeting::ChannelVoiceSessionController *voiceSession,
        const ChannelMenuCallbacks &callbacks);

    static void popupMemberMenu(
        QWidget *parent,
        const QPoint &globalPos,
        const QString &guildId,
        const QString &userId,
        const QString &rawDisplayName,
        const QString &voiceChannelId,
        OpenMeeting::GuildCatalogController *guildCatalog,
        OpenMeeting::ChannelVoiceSessionController *voiceSession,
        OpenMeeting::ContactCatalogController *contactCatalog,
        OpenMeeting::CallInviteController *callInvite,
        const ChannelMenuCallbacks &callbacks);
};

} // namespace MeetingUI
