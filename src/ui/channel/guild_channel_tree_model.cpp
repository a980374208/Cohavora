// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/channel/guild_channel_tree_model.h"

#include "src/core/guild/dnd_schedule_policy.h"

#include <QtCore/QCoreApplication>

#include <algorithm>
#include <map>

namespace MeetingUI {

GuildChannelTreeModel::GuildChannelTreeModel(QObject *parent)
    : QAbstractItemModel(parent)
    , _root(std::make_unique<Node>()) {
    _root->kind = ChannelTreeNodeKind::Root;
}

GuildChannelTreeModel::~GuildChannelTreeModel() = default;

GuildChannelTreeModel::Node *GuildChannelTreeModel::nodeFromIndex(const QModelIndex &index) const {
    if (!index.isValid()) {
        return _root.get();
    }
    return static_cast<Node *>(index.internalPointer());
}

QModelIndex GuildChannelTreeModel::indexForNode(const Node *node) const {
    if (!node || node == _root.get() || !node->parent) {
        return {};
    }
    const auto &siblings = node->parent->children;
    for (size_t i = 0; i < siblings.size(); ++i) {
        if (siblings[i].get() == node) {
            return createIndex(static_cast<int>(i), 0, const_cast<Node *>(node));
        }
    }
    return {};
}

QModelIndex GuildChannelTreeModel::index(int row, int column, const QModelIndex &parent) const {
    if (column != 0 || row < 0) {
        return {};
    }
    Node *parentNode = nodeFromIndex(parent);
    if (!parentNode || row >= static_cast<int>(parentNode->children.size())) {
        return {};
    }
    return createIndex(row, 0, parentNode->children[static_cast<size_t>(row)].get());
}

QModelIndex GuildChannelTreeModel::parent(const QModelIndex &child) const {
    if (!child.isValid()) {
        return {};
    }
    auto *node = static_cast<Node *>(child.internalPointer());
    if (!node || !node->parent || node->parent == _root.get()) {
        return {};
    }
    return indexForNode(node->parent);
}

int GuildChannelTreeModel::rowCount(const QModelIndex &parent) const {
    if (parent.column() > 0) {
        return 0;
    }
    Node *parentNode = nodeFromIndex(parent);
    return parentNode ? static_cast<int>(parentNode->children.size()) : 0;
}

int GuildChannelTreeModel::columnCount(const QModelIndex &) const {
    return 1;
}

Qt::ItemFlags GuildChannelTreeModel::flags(const QModelIndex &index) const {
    if (!index.isValid()) {
        return Qt::NoItemFlags;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

QVariant GuildChannelTreeModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid()) {
        return {};
    }
    const Node *n = nodeFromIndex(index);
    if (!n || n == _root.get()) {
        return {};
    }

    switch (role) {
    case Qt::DisplayRole:
    case Qt::AccessibleTextRole:
    case TreeTitleRole:
        return n->title;
    case TreeNodeKindRole:
        return static_cast<int>(n->kind);
    case TreeGuildIdRole:
        return _guildId;
    case TreeChannelIdRole:
        if (n->kind == ChannelTreeNodeKind::VoiceMember && n->parent) {
            return n->parent->id;
        }
        return n->id;
    case TreeChannelKindStringRole:
        return n->channelKind;
    case TreeCategoryIdRole:
        return n->parentCategoryId;
    case TreePreviewRole:
        return n->preview;
    case TreeUnreadCountRole:
        return n->unreadCount;
    case TreeIsMutedRole:
        return n->muted;
    case TreeIsFollowedRole:
        return n->followed;
    case TreeIsCollapsedPrefRole:
        return n->collapsedPref;
    case TreeIsLockedRole:
        return n->locked;
    case TreeCanInviteRole:
        return n->canInvite;
    case TreeCanManageNodeRole:
        return n->canManageNode;
    case TreeCanCreateInCategoryRole:
        return n->canCreateInCategory;
    case TreeIsSelectedTextRole:
        return n->kind == ChannelTreeNodeKind::TextChannel &&
            _textLayoutActive &&
            !_selectedTextChannelId.isEmpty() &&
            n->id == _selectedTextChannelId;
    case TreeIsActiveVoiceRole:
        return n->kind == ChannelTreeNodeKind::VoiceChannel &&
            !_activeVoiceChannelId.isEmpty() &&
            n->id == _activeVoiceChannelId;
    case TreeHasLiveShareRole:
        return n->hasLiveShare;
    case TreeVoiceMemberCountRole:
        return n->voiceMemberCount;
    case TreeVoiceUserLimitRole:
        return n->voiceUserLimit;
    case TreeIsLocatedFlashRole:
        return n->kind == ChannelTreeNodeKind::VoiceChannel &&
            !_locatedFlashChannelId.isEmpty() &&
            n->id == _locatedFlashChannelId;
    case TreeMemberUserIdRole:
        return n->id;
    case TreeMemberDisplayNameRole:
        return n->title;
    case TreeMemberAvatarColorRole:
        return n->avatarColor;
    case TreeMemberRoleBadgeRole:
        return n->roleBadge;
    case TreeMemberSpeakingRole:
        return n->kind == ChannelTreeNodeKind::VoiceMember && _speakingUserIds.contains(n->id);
    case TreeMemberSelfMutedRole:
        return n->selfMuted;
    case TreeMemberSelfDeafenedRole:
        return n->selfDeafened;
    case TreeMemberServerMutedRole:
        return n->serverMuted;
    case TreeMemberLocallyMutedRole:
        return n->kind == ChannelTreeNodeKind::VoiceMember && _locallyMutedUserIds.contains(n->id);
    case TreeMemberScreenSharingRole:
        return n->screenSharing;
    case TreeMemberIsSelfRole:
        return n->isSelf;
    case Qt::ToolTipRole:
        if (n->kind == ChannelTreeNodeKind::VoiceChannel) {
            return QCoreApplication::translate("MeetingUI", "%1 · Click to expand/collapse members · Double-click to join voice").arg(n->title);
        }
        if (n->kind == ChannelTreeNodeKind::TextChannel) {
            return n->preview.isEmpty() ? QStringLiteral("#%1").arg(n->title)
                                        : QStringLiteral("#%1 — %2").arg(n->title, n->preview);
        }
        return n->title;
    default:
        return {};
    }
}

bool GuildChannelTreeModel::copyNodePayload(Node &dst, const Node &src) {
    bool changed = false;
    auto assign = [&](auto &a, const auto &b) {
        if (a != b) {
            a = b;
            changed = true;
        }
    };
    assign(dst.channelKind, src.channelKind);
    assign(dst.parentCategoryId, src.parentCategoryId);
    assign(dst.title, src.title);
    assign(dst.preview, src.preview);
    assign(dst.unreadCount, src.unreadCount);
    assign(dst.muted, src.muted);
    assign(dst.followed, src.followed);
    assign(dst.collapsedPref, src.collapsedPref);
    assign(dst.locked, src.locked);
    assign(dst.canInvite, src.canInvite);
    assign(dst.canManageNode, src.canManageNode);
    assign(dst.canCreateInCategory, src.canCreateInCategory);
    assign(dst.hasLiveShare, src.hasLiveShare);
    assign(dst.voiceMemberCount, src.voiceMemberCount);
    assign(dst.voiceUserLimit, src.voiceUserLimit);
    assign(dst.avatarColor, src.avatarColor);
    assign(dst.roleBadge, src.roleBadge);
    assign(dst.selfMuted, src.selfMuted);
    assign(dst.selfDeafened, src.selfDeafened);
    assign(dst.serverMuted, src.serverMuted);
    assign(dst.screenSharing, src.screenSharing);
    assign(dst.isSelf, src.isSelf);
    return changed;
}

void GuildChannelTreeModel::syncChildrenIncremental(
        Node *parentNode,
        std::vector<std::unique_ptr<Node>> desired) {
    const QModelIndex parentIdx = indexForNode(parentNode);

    // 1. Remove children that no longer exist (identified by kind + id)
    for (int i = static_cast<int>(parentNode->children.size()) - 1; i >= 0; --i) {
        const Node *cur = parentNode->children[static_cast<size_t>(i)].get();
        const bool stillExists = std::any_of(desired.begin(), desired.end(), [cur](const auto &d) {
            return d->kind == cur->kind && d->id == cur->id;
        });
        if (!stillExists) {
            beginRemoveRows(parentIdx, i, i);
            parentNode->children.erase(parentNode->children.begin() + i);
            endRemoveRows();
        }
    }

    // 2. Insert or reorder/update in desired sequence
    for (size_t targetPos = 0; targetPos < desired.size(); ++targetPos) {
        auto &want = desired[targetPos];
        int existingIdx = -1;
        for (size_t j = targetPos; j < parentNode->children.size(); ++j) {
            if (parentNode->children[j]->kind == want->kind &&
                parentNode->children[j]->id == want->id) {
                existingIdx = static_cast<int>(j);
                break;
            }
        }

        if (existingIdx == static_cast<int>(targetPos)) {
            Node *existing = parentNode->children[targetPos].get();
            if (copyNodePayload(*existing, *want)) {
                const QModelIndex idx = createIndex(static_cast<int>(targetPos), 0, existing);
                emit dataChanged(idx, idx);
            }
            syncChildrenIncremental(existing, std::move(want->children));
        } else {
            if (existingIdx > static_cast<int>(targetPos)) {
                // Remove old position before inserting at targetPos to maintain exact ordering
                beginRemoveRows(parentIdx, existingIdx, existingIdx);
                parentNode->children.erase(parentNode->children.begin() + existingIdx);
                endRemoveRows();
            }
            auto fresh = std::move(want);
            fresh->parent = parentNode;
            std::vector<std::unique_ptr<Node>> nested = std::move(fresh->children);
            fresh->children.clear();
            for (auto &ch : nested) {
                ch->parent = fresh.get();
            }

            const int ins = static_cast<int>(targetPos);
            beginInsertRows(parentIdx, ins, ins);
            parentNode->children.insert(parentNode->children.begin() + ins, std::move(fresh));
            endInsertRows();

            if (!nested.empty()) {
                syncChildrenIncremental(parentNode->children[targetPos].get(), std::move(nested));
            }
        }
    }
}

void GuildChannelTreeModel::syncGuildSnapshot(
        const OpenMeeting::GuildSnapshot *guild,
        const QString &selectedTextChannelId,
        bool textLayoutActive,
        const QString &activeVoiceChannelId,
        const QString &selfUserId,
        const QSet<QString> &speakingUserIds,
        const QSet<QString> &locallyMutedUserIds,
        qint64 nowMs) {
    _selectedTextChannelId = selectedTextChannelId;
    _textLayoutActive = textLayoutActive;
    _activeVoiceChannelId = activeVoiceChannelId;
    _speakingUserIds = speakingUserIds;
    _locallyMutedUserIds = locallyMutedUserIds;

    if (!guild || guild->guildId.isEmpty()) {
        if (!_root->children.empty() || !_guildId.isEmpty()) {
            beginResetModel();
            _guildId.clear();
            _root->children.clear();
            endResetModel();
        }
        return;
    }

    // Compute effective channel/category permissions mirroring server computeChannelEffectivePerms
    const bool isGuildOwnerOrAdmin =
        (!guild->ownerUserId.isEmpty() && guild->ownerUserId == selfUserId) ||
        (guild->myPermissions & OpenMeeting::GuildPerm::Admin) != 0;
    const QSet<QString> myRoleSet(guild->myRoleIds.cbegin(), guild->myRoleIds.cend());
    QHash<QString, const OpenMeeting::GuildChannel *> catById;
    for (const auto &ch : guild->channels) {
        if (ch.isCategory()) {
            catById.insert(ch.channelId, &ch);
        }
    }
    auto applyOvs = [&](qint64 mask, const std::vector<OpenMeeting::ChannelPermOverwrite> &ovs) -> qint64 {
        if (ovs.empty()) return mask;
        for (const auto &ov : ovs) {
            if (ov.targetType == QStringLiteral("everyone")) {
                mask = (mask & ~ov.deny) | (ov.allow & ~OpenMeeting::GuildPerm::Admin);
            }
        }
        qint64 roleAllow = 0;
        qint64 roleDeny = 0;
        for (const auto &ov : ovs) {
            if (ov.targetType == QStringLiteral("role") && myRoleSet.contains(ov.targetId)) {
                roleAllow |= (ov.allow & ~OpenMeeting::GuildPerm::Admin);
                roleDeny |= ov.deny;
            }
        }
        mask = (mask & ~roleDeny) | roleAllow;
        if (!selfUserId.isEmpty()) {
            for (const auto &ov : ovs) {
                if (ov.targetType == QStringLiteral("member") && ov.targetId == selfUserId) {
                    mask = (mask & ~ov.deny) | (ov.allow & ~OpenMeeting::GuildPerm::Admin);
                }
            }
        }
        return mask & ~OpenMeeting::GuildPerm::Admin;
    };
    auto effectivePermsFor = [&](const OpenMeeting::GuildChannel &ch) -> qint64 {
        if (isGuildOwnerOrAdmin) return OpenMeeting::GuildPerm::All;
        qint64 eff = guild->myPermissions;
        if (eff > 0 && eff < (1LL << 12)) {
            eff |= OpenMeeting::GuildPerm::ExtendedMemberDefaults;
        }
        if (!ch.parentId.isEmpty()) {
            if (const auto *p = catById.value(ch.parentId, nullptr)) {
                eff = applyOvs(eff, p->overwrites);
            }
        }
        return applyOvs(eff, ch.overwrites);
    };
    auto canEditCh = [&](const OpenMeeting::GuildChannel &ch, qint64 eff) -> bool {
        if (isGuildOwnerOrAdmin) return true;
        if (OpenMeeting::GuildPerm::hasPermission(eff, OpenMeeting::GuildPerm::ManageRoles)) return true;
        if (ch.isVoice()) return OpenMeeting::GuildPerm::hasPermission(eff, OpenMeeting::GuildPerm::ManageVoiceCh);
        if (ch.isText()) return OpenMeeting::GuildPerm::hasPermission(eff, OpenMeeting::GuildPerm::ManageTextCh);
        return OpenMeeting::GuildPerm::hasPermission(eff, OpenMeeting::GuildPerm::ManageTextCh) ||
            OpenMeeting::GuildPerm::hasPermission(eff, OpenMeeting::GuildPerm::ManageVoiceCh);
    };
    const bool guildCanCreateText = isGuildOwnerOrAdmin ||
        OpenMeeting::GuildPerm::hasPermission(guild->myPermissions, OpenMeeting::GuildPerm::ManageTextCh);
    const bool guildCanCreateVoice = isGuildOwnerOrAdmin ||
        OpenMeeting::GuildPerm::hasPermission(guild->myPermissions, OpenMeeting::GuildPerm::ManageVoiceCh);

    // Organize channels: preserve server categories if present, while ensuring clean
    // Text Channels and Voice Channels groups matching Oopz visual design.
    // Map channelId -> voice member states first so hide-muted filtering keeps active/occupied channels visible.
    QHash<QString, std::vector<OpenMeeting::VoiceMemberState>> voiceByChannel;
    for (const auto &vs : guild->voiceStates) {
        voiceByChannel[vs.channelId].push_back(vs);
    }

    std::vector<OpenMeeting::GuildChannel> categories;
    std::vector<OpenMeeting::GuildChannel> textChannels;
    std::vector<OpenMeeting::GuildChannel> voiceChannels;
    for (const auto &ch : guild->channels) {
        const qint64 eff = effectivePermsFor(ch);
        const bool canEdit = canEditCh(ch, eff);
        if (!OpenMeeting::GuildPerm::hasPermission(eff, OpenMeeting::GuildPerm::View) && !canEdit) {
            continue;
        }
        if (ch.isCategory()) {
            categories.push_back(ch);
            continue;
        }
        const bool isMuted = cohavora::guild::IsDndMutedAt(ch.muteUntilMs, nowMs);
        if (_hideMutedChannels && isMuted) {
            const bool keepVisible =
                (ch.isText() && ch.channelId == _selectedTextChannelId) ||
                (ch.isVoice() && (ch.channelId == _activeVoiceChannelId ||
                                  !voiceByChannel.value(ch.channelId).empty()));
            if (!keepVisible) {
                continue;
            }
        }
        if (ch.isVoice()) voiceChannels.push_back(ch);
        else if (ch.isText()) textChannels.push_back(ch);
    }

    auto byPosition = [](const OpenMeeting::GuildChannel &a, const OpenMeeting::GuildChannel &b) {
        if (a.position != b.position) return a.position < b.position;
        return a.channelId < b.channelId;
    };
    std::sort(categories.begin(), categories.end(), byPosition);
    std::sort(textChannels.begin(), textChannels.end(), byPosition);
    std::sort(voiceChannels.begin(), voiceChannels.end(), byPosition);
    for (auto it = voiceByChannel.begin(); it != voiceByChannel.end(); ++it) {
        std::sort(it->begin(), it->end(), [&](const auto &a, const auto &b) {
            const bool aSelf = (!selfUserId.isEmpty() && a.userId == selfUserId);
            const bool bSelf = (!selfUserId.isEmpty() && b.userId == selfUserId);
            if (aSelf != bSelf) return aSelf;
            if (a.joinedAtMs != b.joinedAtMs) return a.joinedAtMs < b.joinedAtMs;
            return a.userId < b.userId;
        });
    }

    auto makeTextNode = [&](const OpenMeeting::GuildChannel &ch) {
        auto node = std::make_unique<Node>();
        node->kind = ChannelTreeNodeKind::TextChannel;
        node->id = ch.channelId;
        node->channelKind = QStringLiteral("text");
        node->parentCategoryId = ch.parentId;
        node->title = ch.name;
        const QString preview = ch.lastMsgPreview.trimmed();
        node->preview = !preview.isEmpty() ? preview : ch.topic.trimmed();
        node->unreadCount = std::max(0, ch.unreadCount);
        node->muted = cohavora::guild::IsDndMutedAt(ch.muteUntilMs, nowMs);
        node->followed = ch.followed;
        node->locked = ch.locked;
        const qint64 eff = effectivePermsFor(ch);
        node->canInvite = isGuildOwnerOrAdmin ||
            OpenMeeting::GuildPerm::hasPermission(eff, OpenMeeting::GuildPerm::CreateInvite);
        node->canManageNode = canEditCh(ch, eff);
        return node;
    };

    auto makeVoiceNode = [&](const OpenMeeting::GuildChannel &ch) {
        auto node = std::make_unique<Node>();
        node->kind = ChannelTreeNodeKind::VoiceChannel;
        node->id = ch.channelId;
        node->channelKind = QStringLiteral("voice");
        node->parentCategoryId = ch.parentId;
        node->title = ch.name;
        node->unreadCount = std::max(0, ch.unreadCount);
        node->muted = cohavora::guild::IsDndMutedAt(ch.muteUntilMs, nowMs);
        node->followed = ch.followed;
        node->collapsedPref = ch.collapsed;
        node->locked = ch.locked;
        const qint64 eff = effectivePermsFor(ch);
        node->canInvite = isGuildOwnerOrAdmin ||
            OpenMeeting::GuildPerm::hasPermission(eff, OpenMeeting::GuildPerm::CreateInvite);
        node->canManageNode = canEditCh(ch, eff);
        node->voiceUserLimit = ch.userLimit > 0 ? ch.userLimit : 50;

        const auto membersIt = voiceByChannel.constFind(ch.channelId);
        if (membersIt != voiceByChannel.cend()) {
            node->voiceMemberCount = static_cast<int>(membersIt->size());
            for (const auto &m : *membersIt) {
                if (m.screenSharing) {
                    node->hasLiveShare = true;
                }
                auto mNode = std::make_unique<Node>();
                mNode->kind = ChannelTreeNodeKind::VoiceMember;
                mNode->parent = node.get();
                mNode->id = m.userId;
                mNode->isSelf = (!selfUserId.isEmpty() && m.userId == selfUserId);
                mNode->title = mNode->isSelf
                    ? QCoreApplication::translate("MeetingUI", "%1 (Me)").arg(m.displayName())
                    : m.displayName();
                mNode->avatarColor = m.avatarColor;
                mNode->roleBadge = m.roleBadge;
                mNode->selfMuted = m.selfMuted;
                mNode->selfDeafened = m.selfDeafened;
                mNode->serverMuted = m.serverMuted;
                mNode->screenSharing = m.screenSharing;
                node->children.push_back(std::move(mNode));
            }
        }
        return node;
    };

    std::vector<std::unique_ptr<Node>> desiredCategories;

    // Build custom categories if server provided category channels, plus default Text/Voice buckets
    QSet<QString> placedText;
    QSet<QString> placedVoice;

    for (const auto &cat : categories) {
        std::vector<std::unique_ptr<Node>> catChildren;
        bool catHasTextChild = false;
        bool hasVoiceChild = false;
        for (const auto &tc : textChannels) {
            if (tc.parentId == cat.channelId) {
                catChildren.push_back(makeTextNode(tc));
                placedText.insert(tc.channelId);
                catHasTextChild = true;
            }
        }
        for (const auto &vc : voiceChannels) {
            if (vc.parentId == cat.channelId) {
                catChildren.push_back(makeVoiceNode(vc));
                placedVoice.insert(vc.channelId);
                hasVoiceChild = true;
            }
        }
        auto catNode = std::make_unique<Node>();
        catNode->kind = ChannelTreeNodeKind::Category;
        catNode->id = cat.channelId;
        catNode->parentCategoryId = cat.channelId;
        catNode->title = cat.name;
        catNode->channelKind = hasVoiceChild && !catHasTextChild
            ? QStringLiteral("voice")
            : (!catHasTextChild &&
               (cat.name.contains(QStringLiteral("语音")) ||
                cat.name.contains(QStringLiteral("Voice"), Qt::CaseInsensitive))
                ? QStringLiteral("voice")
                : QStringLiteral("text"));
        catNode->collapsedPref = cat.collapsed;
        const qint64 catEff = effectivePermsFor(cat);
        catNode->canManageNode = canEditCh(cat, catEff);
        catNode->canCreateInCategory = guildCanCreateText || guildCanCreateVoice ||
            OpenMeeting::GuildPerm::hasPermission(catEff, OpenMeeting::GuildPerm::ManageTextCh) ||
            OpenMeeting::GuildPerm::hasPermission(catEff, OpenMeeting::GuildPerm::ManageVoiceCh);
        for (auto &c : catChildren) {
            c->parent = catNode.get();
        }
        catNode->children = std::move(catChildren);
        desiredCategories.push_back(std::move(catNode));
    }

    std::vector<std::unique_ptr<Node>> uncategorizedText;
    for (const auto &tc : textChannels) {
        if (!placedText.contains(tc.channelId)) {
            uncategorizedText.push_back(makeTextNode(tc));
        }
    }
    if (!uncategorizedText.empty() || categories.empty()) {
        auto textCat = std::make_unique<Node>();
        textCat->kind = ChannelTreeNodeKind::Category;
        textCat->id = QStringLiteral("__builtin_text__");
        textCat->channelKind = QStringLiteral("text");
        textCat->title = QCoreApplication::translate("MeetingUI", "Text Channels");
        textCat->canCreateInCategory = guildCanCreateText;
        for (auto &c : uncategorizedText) {
            c->parent = textCat.get();
        }
        textCat->children = std::move(uncategorizedText);
        desiredCategories.push_back(std::move(textCat));
    }

    std::vector<std::unique_ptr<Node>> uncategorizedVoice;
    for (const auto &vc : voiceChannels) {
        if (!placedVoice.contains(vc.channelId)) {
            uncategorizedVoice.push_back(makeVoiceNode(vc));
        }
    }
    if (!uncategorizedVoice.empty() || categories.empty()) {
        auto voiceCat = std::make_unique<Node>();
        voiceCat->kind = ChannelTreeNodeKind::Category;
        voiceCat->id = QStringLiteral("__builtin_voice__");
        voiceCat->channelKind = QStringLiteral("voice");
        voiceCat->title = QCoreApplication::translate("MeetingUI", "Voice Channels");
        voiceCat->canCreateInCategory = guildCanCreateVoice;
        for (auto &c : uncategorizedVoice) {
            c->parent = voiceCat.get();
        }
        voiceCat->children = std::move(uncategorizedVoice);
        desiredCategories.push_back(std::move(voiceCat));
    }

    if (_guildId != guild->guildId) {
        beginResetModel();
        _guildId = guild->guildId;
        _root->children.clear();
        for (auto &cat : desiredCategories) {
            cat->parent = _root.get();
            _root->children.push_back(std::move(cat));
        }
        endResetModel();
        return;
    }

    syncChildrenIncremental(_root.get(), std::move(desiredCategories));
    // Notify dynamic selection/speaking roles on visible nodes without resetting structure
    for (size_t i = 0; i < _root->children.size(); ++i) {
        const Node *cat = _root->children[i].get();
        if (!cat->children.empty()) {
            const QModelIndex catIdx = createIndex(static_cast<int>(i), 0, const_cast<Node *>(cat));
            emit dataChanged(
                index(0, 0, catIdx),
                index(static_cast<int>(cat->children.size()) - 1, 0, catIdx),
                {TreeIsSelectedTextRole, TreeIsActiveVoiceRole, TreeIsLocatedFlashRole});
            for (size_t j = 0; j < cat->children.size(); ++j) {
                const Node *ch = cat->children[j].get();
                if (!ch->children.empty()) {
                    const QModelIndex chIdx = createIndex(static_cast<int>(j), 0, const_cast<Node *>(ch));
                    emit dataChanged(
                        index(0, 0, chIdx),
                        index(static_cast<int>(ch->children.size()) - 1, 0, chIdx),
                        {TreeMemberSpeakingRole, TreeMemberLocallyMutedRole});
                }
            }
        }
    }
}

void GuildChannelTreeModel::setSelectedTextSelection(
        const QString &selectedTextChannelId,
        bool textLayoutActive) {
    if (_selectedTextChannelId == selectedTextChannelId &&
        _textLayoutActive == textLayoutActive) {
        return;
    }
    _selectedTextChannelId = selectedTextChannelId;
    _textLayoutActive = textLayoutActive;
    for (size_t i = 0; i < _root->children.size(); ++i) {
        const Node *cat = _root->children[i].get();
        if (!cat->children.empty()) {
            const QModelIndex catIdx = createIndex(static_cast<int>(i), 0, const_cast<Node *>(cat));
            emit dataChanged(
                index(0, 0, catIdx),
                index(static_cast<int>(cat->children.size()) - 1, 0, catIdx),
                {TreeIsSelectedTextRole});
        }
    }
}

void GuildChannelTreeModel::setSpeakingUsers(const QSet<QString> &speakingUserIds) {
    if (_speakingUserIds == speakingUserIds) {
        return;
    }
    _speakingUserIds = speakingUserIds;
    for (size_t i = 0; i < _root->children.size(); ++i) {
        const Node *cat = _root->children[i].get();
        for (size_t j = 0; j < cat->children.size(); ++j) {
            const Node *ch = cat->children[j].get();
            if (!ch->children.empty()) {
                const QModelIndex chIdx = createIndex(static_cast<int>(j), 0, const_cast<Node *>(ch));
                emit dataChanged(
                    index(0, 0, chIdx),
                    index(static_cast<int>(ch->children.size()) - 1, 0, chIdx),
                    {TreeMemberSpeakingRole});
            }
        }
    }
}

void GuildChannelTreeModel::setLocallyMutedUsers(const QSet<QString> &locallyMutedUserIds) {
    if (_locallyMutedUserIds == locallyMutedUserIds) {
        return;
    }
    _locallyMutedUserIds = locallyMutedUserIds;
    for (size_t i = 0; i < _root->children.size(); ++i) {
        const Node *cat = _root->children[i].get();
        for (size_t j = 0; j < cat->children.size(); ++j) {
            const Node *ch = cat->children[j].get();
            if (!ch->children.empty()) {
                const QModelIndex chIdx = createIndex(static_cast<int>(j), 0, const_cast<Node *>(ch));
                emit dataChanged(
                    index(0, 0, chIdx),
                    index(static_cast<int>(ch->children.size()) - 1, 0, chIdx),
                    {TreeMemberLocallyMutedRole});
            }
        }
    }
}

void GuildChannelTreeModel::setLocatedFlashChannelId(const QString &channelId) {
    if (_locatedFlashChannelId == channelId) {
        return;
    }
    _locatedFlashChannelId = channelId;
    for (size_t i = 0; i < _root->children.size(); ++i) {
        const Node *cat = _root->children[i].get();
        if (!cat->children.empty()) {
            const QModelIndex catIdx = createIndex(static_cast<int>(i), 0, const_cast<Node *>(cat));
            emit dataChanged(
                index(0, 0, catIdx),
                index(static_cast<int>(cat->children.size()) - 1, 0, catIdx),
                {TreeIsLocatedFlashRole});
        }
    }
}

QModelIndex GuildChannelTreeModel::findChannelIndex(const QString &channelId) const {
    if (channelId.isEmpty()) {
        return {};
    }
    for (size_t i = 0; i < _root->children.size(); ++i) {
        const Node *cat = _root->children[i].get();
        if (cat->id == channelId) {
            return createIndex(static_cast<int>(i), 0, const_cast<Node *>(cat));
        }
        for (size_t j = 0; j < cat->children.size(); ++j) {
            const Node *ch = cat->children[j].get();
            if (ch->id == channelId) {
                return createIndex(static_cast<int>(j), 0, const_cast<Node *>(ch));
            }
        }
    }
    return {};
}

QList<QModelIndex> GuildChannelTreeModel::categoryIndices() const {
    QList<QModelIndex> list;
    list.reserve(static_cast<int>(_root->children.size()));
    for (size_t i = 0; i < _root->children.size(); ++i) {
        list.push_back(createIndex(static_cast<int>(i), 0, _root->children[i].get()));
    }
    return list;
}

} // namespace MeetingUI
