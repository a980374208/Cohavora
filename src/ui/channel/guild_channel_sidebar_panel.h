// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/guild_types.h"
#include "src/ui/channel/channel_ui_palette.h"
#include "src/ui/channel/guild_channel_tree_model.h"

#include <QtCore/QPoint>
#include <QtCore/QSet>
#include <QtCore/QTimer>
#include <QtWidgets/QLabel>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QStyledItemDelegate>
#include <QtWidgets/QTreeView>
#include <QtWidgets/QWidget>

namespace MeetingUI {

class GuildChannelTreeDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit GuildChannelTreeDelegate(QTreeView *treeView, QObject *parent = nullptr);

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option, const QModelIndex &index) override;

    static QRect categoryAddButtonRect(const QRect &itemRect);
    static QRect categoryEditButtonRect(const QRect &itemRect);
    static QRect textChannelInviteRect(const QRect &itemRect, bool canManage);
    static QRect textChannelEditRect(const QRect &itemRect);
    static QRect voiceChannelInviteRect(const QRect &itemRect, bool canManage);
    static QRect voiceChannelEditRect(const QRect &itemRect);
    static bool hitsActionButton(const QModelIndex &index,
                                 const QRect &itemRect,
                                 const QPoint &pos);

signals:
    void createChannelClicked(const QString &guildId,
                              const QString &channelKind,
                              const QString &parentCategoryId);
    void quickInviteClicked(const QString &guildId,
                            const QString &channelId,
                            const QString &channelName);
    void editChannelClicked(const QString &guildId, const QString &channelId);

private:
    QTreeView *_treeView = nullptr;
    mutable ChannelUi::IconBank _icons;
};

// Left-2 upper panel when a Guild (Server) is selected:
// Server header (name, DND icon, menu button, copyable ID chip, node chip, Ctrl+K)
// + GuildChannelTreeView (100% MVD with 220ms voice single-click collapse vs double-click join rule)
class GuildChannelSidebarPanel final : public QWidget {
    Q_OBJECT
public:
    static constexpr int kVoiceSingleClickDebounceMs = 220;

    explicit GuildChannelSidebarPanel(QWidget *parent = nullptr);

    GuildChannelTreeModel *treeModel() const noexcept { return _treeModel; }
    QTreeView *treeView() const noexcept { return _treeView; }

    void syncGuildSnapshot(const OpenMeeting::GuildSnapshot *guild,
                           const QString &selectedTextChannelId,
                           bool textLayoutActive,
                           const QString &activeVoiceChannelId,
                           const QString &selfUserId,
                           const QSet<QString> &speakingUserIds,
                           const QSet<QString> &locallyMutedUserIds,
                           qint64 nowMs);

    void collapseAllCategories();
    void expandAllCategories();
    void setVoiceChannelCollapsed(const QString &channelId, bool collapsed);
    bool isVoiceChannelCollapsed(const QString &channelId) const;
    bool isHideMutedChannelsEnabled(const QString &guildId) const;
    void setHideMutedChannelsEnabled(const QString &guildId, bool hide);
    void locateVoiceChannel(const QString &channelId);

    void refreshTheme();
    void retranslateUi();

signals:
    void serverMenuRequested(const QString &guildId, const QPoint &globalPos);
    void quickSwitcherRequested();
    void createChannelRequested(const QString &guildId,
                                const QString &channelKind,
                                const QString &parentCategoryId);
    void inviteToChannelRequested(const QString &guildId,
                                  const QString &channelId,
                                  const QString &channelName);
    void editChannelRequested(const QString &guildId, const QString &channelId);
    void textChannelSelected(const QString &guildId, const QString &channelId);
    void voiceChannelJoinRequested(const QString &guildId, const QString &channelId);
    void liveMemberWatchRequested(const QString &guildId,
                                  const QString &voiceChannelId,
                                  const QString &memberUserId);
    void voiceChannelCollapsedToggled(const QString &guildId,
                                      const QString &channelId,
                                      bool collapsed);
    void categoryContextMenuRequested(const QString &guildId,
                                      const QString &categoryId,
                                      bool isBuiltin,
                                      bool isExpanded,
                                      const QPoint &globalPos);
    void channelContextMenuRequested(const QString &guildId,
                                     const QString &channelId,
                                     bool isVoice,
                                     const QPoint &globalPos);
    void memberContextMenuRequested(const QString &guildId,
                                    const QString &userId,
                                    const QString &displayName,
                                    const QString &voiceChannelId,
                                    const QPoint &globalPos);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void applyInitialExpansionForGuild(const QString &guildId);
    void onTreeClicked(const QModelIndex &index);
    void onTreeDoubleClicked(const QModelIndex &index);
    void onVoiceSingleClickTimeout();

    QString _currentGuildId;
    QString _currentGuildCode;
    QString _lastExpandedInitGuildId;

    QLabel *_guildNameLabel = nullptr;
    QLabel *_guildDndIconLabel = nullptr;
    QPushButton *_guildMenuBtn = nullptr;
    QPushButton *_guildIdChipBtn = nullptr;
    QLabel *_regionChipLabel = nullptr;
    QPushButton *_quickSearchBtn = nullptr;

    QTreeView *_treeView = nullptr;
    GuildChannelTreeModel *_treeModel = nullptr;
    GuildChannelTreeDelegate *_treeDelegate = nullptr;

    QTimer _voiceSingleClickTimer;
    QString _pendingClickGuildId;
    QString _pendingClickVoiceChannelId;

    QTimer _idCopiedRestoreTimer;
    QTimer _locateFlashTimer;
    QHash<QString, bool> _hideMutedCache;
    ChannelUi::IconBank _icons;
};

} // namespace MeetingUI
