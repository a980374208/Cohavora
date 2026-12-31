// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/net/guild_types.h"

#include <QtCore/QAbstractItemModel>
#include <QtCore/QHash>
#include <QtCore/QSet>
#include <QtCore/QString>

#include <memory>
#include <vector>

namespace MeetingUI {

enum class ChannelTreeNodeKind : int {
    Root = 0,
    Category = 1,
    TextChannel = 2,
    VoiceChannel = 3,
    VoiceMember = 4,
};

enum ChannelTreeRole : int {
    TreeNodeKindRole = Qt::UserRole + 1,
    TreeGuildIdRole,
    TreeChannelIdRole,
    TreeChannelKindStringRole, // "text" | "voice"
    TreeCategoryIdRole,
    TreeTitleRole,
    TreePreviewRole,
    TreeUnreadCountRole,
    TreeIsMutedRole,
    TreeIsFollowedRole,
    TreeIsCollapsedPrefRole,
    TreeIsLockedRole,
    TreeCanInviteRole,
    TreeCanManageNodeRole,
    TreeCanCreateInCategoryRole,
    TreeIsSelectedTextRole,
    TreeIsActiveVoiceRole,
    TreeHasLiveShareRole,
    TreeVoiceMemberCountRole,
    TreeVoiceUserLimitRole,
    TreeIsLocatedFlashRole,

    // Voice presence member child roles
    TreeMemberUserIdRole,
    TreeMemberDisplayNameRole,
    TreeMemberAvatarColorRole,
    TreeMemberRoleBadgeRole,
    TreeMemberSpeakingRole,
    TreeMemberSelfMutedRole,
    TreeMemberSelfDeafenedRole,
    TreeMemberServerMutedRole,
    TreeMemberLocallyMutedRole,
    TreeMemberScreenSharingRole,
    TreeMemberIsSelfRole,
};

// Hierarchical QAbstractItemModel for GuildChannelTreeView.
// Performs in-place incremental updates (beginInsertRows/endInsertRows/beginRemoveRows/dataChanged)
// whenever the guildId stays the same so single-click / double-click timers and QTreeView
// expansion states never suffer from beginResetModel node invalidation!
class GuildChannelTreeModel final : public QAbstractItemModel {
    Q_OBJECT
public:
    explicit GuildChannelTreeModel(QObject *parent = nullptr);
    ~GuildChannelTreeModel() override;

    QModelIndex index(int row, int column, const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &child) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;

    void syncGuildSnapshot(const OpenMeeting::GuildSnapshot *guild,
                           const QString &selectedTextChannelId,
                           bool textLayoutActive,
                           const QString &activeVoiceChannelId,
                           const QString &selfUserId,
                           const QSet<QString> &speakingUserIds,
                           const QSet<QString> &locallyMutedUserIds,
                           qint64 nowMs);

    void setSelectedTextSelection(const QString &selectedTextChannelId, bool textLayoutActive);
    void setSpeakingUsers(const QSet<QString> &speakingUserIds);
    void setLocallyMutedUsers(const QSet<QString> &locallyMutedUserIds);
    void setLocatedFlashChannelId(const QString &channelId);
    void setHideMutedChannels(bool hide) noexcept { _hideMutedChannels = hide; }
    bool hideMutedChannels() const noexcept { return _hideMutedChannels; }

    QModelIndex findChannelIndex(const QString &channelId) const;
    QList<QModelIndex> categoryIndices() const;
    const QString &currentGuildId() const noexcept { return _guildId; }

private:
    struct Node {
        ChannelTreeNodeKind kind = ChannelTreeNodeKind::Root;
        Node *parent = nullptr;
        std::vector<std::unique_ptr<Node>> children;

        QString id; // category key, channelId, or userId
        QString channelKind; // "text" | "voice"
        QString parentCategoryId;
        QString title;
        QString preview;
        int unreadCount = 0;
        bool muted = false;
        bool followed = false;
        bool collapsedPref = false;
        bool locked = false;
        bool canInvite = false;
        bool canManageNode = false;
        bool canCreateInCategory = false;
        bool hasLiveShare = false;
        int voiceMemberCount = 0;
        int voiceUserLimit = 0;

        // VoiceMember fields
        QString avatarColor;
        QString roleBadge;
        bool selfMuted = false;
        bool selfDeafened = false;
        bool serverMuted = false;
        bool screenSharing = false;
        bool isSelf = false;
    };

    Node *nodeFromIndex(const QModelIndex &index) const;
    QModelIndex indexForNode(const Node *node) const;
    void syncChildrenIncremental(Node *parentNode, std::vector<std::unique_ptr<Node>> desired);
    bool copyNodePayload(Node &dst, const Node &src);

    std::unique_ptr<Node> _root;
    QString _guildId;
    QString _selectedTextChannelId;
    bool _textLayoutActive = true;
    QString _activeVoiceChannelId;
    QString _locatedFlashChannelId;
    bool _hideMutedChannels = false;
    QSet<QString> _speakingUserIds;
    QSet<QString> _locallyMutedUserIds;
};

} // namespace MeetingUI
