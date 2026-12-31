// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessNativeBridge } from 'core_kernel';
import {
  ChannelMessage,
  CohavoraLazyDataSource,
  ContactPresenceSnapshot,
  ContactUser,
  DmMessage,
  DmThread,
  FriendRequestItem,
  FriendRequestStatus,
  GUILD_PERM_MANAGE_MSG,
  GUILD_PERM_MANAGE_TEXT_CH,
  GUILD_PERM_MANAGE_VOICE_CH,
  GuildChannel,
  GuildManagementRoleSpec,
  GuildMember,
  GuildRole,
  GuildSnapshot,
  GuildTemplateChannelPreview,
  GuildTemplateItem,
  MessageReaction,
  UserPresenceStatus,
  VoiceMemberState,
  contactDisplayName,
  copyGuildChannel,
  copyVoiceMemberState,
  hasGuildPermission,
  resolveChannelMediaUrl
} from 'core_model';
import { ChannelStrings } from './ChannelStrings';
import {
  ChannelFriendRowItem,
  ChannelFriendRowKind,
  ChannelMessageRowItem,
  ChannelMessageRowKind,
  ChannelTreeRowKind,
  DmThreadRowItem,
  FlattenedChannelTreeNode,
  FriendFilterKind,
  GuildMemberRosterRowItem,
  GuildRailItem,
  GuildRailItemKind,
  GuildRosterRowKind,
  QuickSwitcherRowItem,
  QuickSwitcherTargetKind,
  RoleOptionRowItem,
  TemplateCardRowItem,
  TemplatePreviewRowItem,
  TemplatePreviewRowKind,
  VoiceStageMemberCardItem,
  buildReactionsSignature,
  channelFriendRowKey,
  channelFriendRowRenderKey,
  channelFriendRowSameContent,
  channelMessageRowKey,
  channelMessageRowRenderKey,
  channelMessageRowSameContent,
  channelTreeNodeKey,
  channelTreeNodeRenderKey,
  channelTreeNodeSameContent,
  cloneReactionArray,
  copyFlattenedTreeNode,
  dmThreadRowKey,
  dmThreadRowRenderKey,
  dmThreadRowSameContent,
  formatClockHhMm,
  formatDateYmd,
  guildRailItemKey,
  guildRailItemRenderKey,
  guildRailItemSameContent,
  guildRosterRowKey,
  guildRosterRowRenderKey,
  guildRosterRowSameContent,
  normalizeReactionsForUser,
  quickSwitcherRowKey,
  quickSwitcherRowRenderKey,
  quickSwitcherRowSameContent,
  roleOptionRowKey,
  roleOptionRowRenderKey,
  roleOptionRowSameContent,
  stageMemberCardKey,
  stageMemberCardRenderKey,
  stageMemberCardSameContent,
  templateCardKey,
  templateCardRenderKey,
  templateCardSameContent,
  templatePreviewRowKey,
  templatePreviewRowRenderKey,
  templatePreviewRowSameContent
} from './ChannelTypes';

/**
 * Left-1 60vp vertical navigation rail MVD model:
 * [0] Friends / Direct Messages
 * [1] Horizontal Divider
 * [2..N] Joined Server icons
 * [N+1] '+' Create / Join Server
 */
export class GuildRailLazyModel extends CohavoraLazyDataSource<GuildRailItem> {
  public syncRail(
    guilds: Array<GuildSnapshot>,
    friendsSelected: boolean,
    selectedGuildId: string,
    activeVoiceGuildId: string,
    friendsUnreadAndRequestsCount: number,
    friendsLabel: string,
    addServerLabel: string,
    nowMs: number = Date.now()
  ): void {
    const next: Array<GuildRailItem> = [];
    next.push({
      key: 'rail:friends_dm',
      kind: GuildRailItemKind.FRIENDS_DM,
      guildId: '',
      name: friendsLabel,
      iconText: 'DM',
      iconColor: '#10B981',
      active: friendsSelected,
      connectedVoice: false,
      dndMuted: false,
      unreadCount: Math.max(0, friendsUnreadAndRequestsCount)
    });
    next.push({
      key: 'rail:divider',
      kind: GuildRailItemKind.DIVIDER,
      guildId: '',
      name: '',
      iconText: '',
      iconColor: '',
      active: false,
      connectedVoice: false,
      dndMuted: false,
      unreadCount: 0
    });
    for (let i: number = 0; i < guilds.length; i++) {
      const g: GuildSnapshot = guilds[i];
      const dndMuted: boolean = BusinessNativeBridge.guildIsDndMutedAt(g.muteUntilMs, nowMs);
      let unreadSum: number = g.unreadCount;
      if (unreadSum <= 0) {
        for (let c: number = 0; c < g.channels.length; c++) {
          const ch: GuildChannel = g.channels[c];
          if (!BusinessNativeBridge.guildIsDndMutedAt(ch.muteUntilMs, nowMs)) {
            unreadSum += Math.max(0, ch.unreadCount);
          }
        }
      }
      const fallbackIcon: string = g.name.trim().length > 0 ? g.name.trim().substring(0, 2).toUpperCase() : 'G';
      next.push({
        key: `rail:guild:${g.guildId}`,
        kind: GuildRailItemKind.GUILD,
        guildId: g.guildId,
        name: g.name,
        iconText: g.iconText.trim().length > 0 ? g.iconText.trim() : fallbackIcon,
        iconColor: g.iconColor.trim().length > 0 ? g.iconColor.trim() : '#10B981',
        active: !friendsSelected && g.guildId === selectedGuildId,
        connectedVoice: activeVoiceGuildId.length > 0 && activeVoiceGuildId === g.guildId,
        dndMuted: dndMuted,
        unreadCount: dndMuted ? 0 : unreadSum
      });
    }
    next.push({
      key: 'rail:add_guild',
      kind: GuildRailItemKind.ADD_GUILD,
      guildId: '',
      name: addServerLabel,
      iconText: '+',
      iconColor: '#22C55E',
      active: false,
      connectedVoice: false,
      dndMuted: false,
      unreadCount: 0
    });
    this.updateItems(next, guildRailItemKey, guildRailItemSameContent, guildRailItemRenderKey);
  }
}

export class DmThreadLazyModel extends CohavoraLazyDataSource<DmThreadRowItem> {
  public syncThreads(
    threads: Array<DmThread>,
    selectedThreadId: string,
    searchQuery: string,
    presence: ContactPresenceSnapshot
  ): void {
    const q: string = searchQuery.trim().toLowerCase();
    const sorted: Array<DmThread> = [];
    for (let i: number = 0; i < threads.length; i++) {
      sorted.push(threads[i]);
    }
    sorted.sort((a: DmThread, b: DmThread): number => b.lastMsgAtMs - a.lastMsgAtMs);

    const next: Array<DmThreadRowItem> = [];
    for (let i: number = 0; i < sorted.length; i++) {
      const t: DmThread = sorted[i];
      if (
        q.length > 0 &&
        !t.peerNickname.toLowerCase().includes(q) &&
        !t.peerUserId.toLowerCase().includes(q) &&
        !t.lastPreview.toLowerCase().includes(q)
      ) {
        continue;
      }
      const presEntry = presence.statusFor(t.peerUserId);
      const isOnline: boolean =
        t.online ||
        presEntry === UserPresenceStatus.ONLINE ||
        presEntry === UserPresenceStatus.IN_MEETING ||
        presEntry === UserPresenceStatus.BUSY;
      next.push({
        threadId: t.threadId,
        peerUserId: t.peerUserId,
        peerNickname: t.peerNickname.trim().length > 0 ? t.peerNickname : t.peerUserId,
        peerSignature: t.peerSignature,
        isSystem: t.isSystem,
        systemBadge: t.systemBadge,
        online: isOnline,
        lastPreview: t.lastPreview,
        lastMsgAtMs: t.lastMsgAtMs,
        unreadCount: Math.max(0, t.unreadCount),
        selected: t.threadId === selectedThreadId
      });
    }
    this.updateItems(next, dmThreadRowKey, dmThreadRowSameContent, dmThreadRowRenderKey);
  }
}

export class ChannelFriendsLazyModel extends CohavoraLazyDataSource<ChannelFriendRowItem> {
  public syncFriendsAndRequests(
    friends: Array<ContactUser>,
    requests: Array<FriendRequestItem>,
    presence: ContactPresenceSnapshot,
    filter: FriendFilterKind,
    searchQuery: string,
    canPullToVoice: boolean
  ): void {
    const q: string = searchQuery.trim().toLowerCase();
    const next: Array<ChannelFriendRowItem> = [];

    if (filter === FriendFilterKind.REQUESTS) {
      for (let i: number = 0; i < requests.length; i++) {
        const r: FriendRequestItem = requests[i];
        if (r.handleResult !== FriendRequestStatus.PENDING) {
          continue;
        }
        const name: string = r.fromNickname.trim().length > 0 ? r.fromNickname : r.fromUserId;
        if (q.length > 0 && !name.toLowerCase().includes(q) && !r.fromUserId.toLowerCase().includes(q)) {
          continue;
        }
        next.push({
          key: `req:${r.requestId}`,
          kind: ChannelFriendRowKind.REQUEST,
          userId: r.fromUserId,
          displayName: name,
          subtitle: r.reqMsg,
          faceUrl: resolveChannelMediaUrl(r.fromFaceUrl),
          presenceStatus: UserPresenceStatus.UNKNOWN,
          isIntimate: false,
          isBlocked: false,
          canPullToVoice: false,
          requestId: r.requestId,
          requestGreeting: r.reqMsg,
          requestStatus: r.handleResult
        });
      }
      this.updateItems(next, channelFriendRowKey, channelFriendRowSameContent, channelFriendRowRenderKey);
      return;
    }

    for (let i: number = 0; i < friends.length; i++) {
      const f: ContactUser = friends[i];
      const blocked: boolean = f.isBlocked === true;
      const intimate: boolean = f.isIntimate === true;
      const status: UserPresenceStatus = presence.statusFor(f.userId);
      const isOnline: boolean =
        status === UserPresenceStatus.ONLINE ||
        status === UserPresenceStatus.IN_MEETING ||
        status === UserPresenceStatus.BUSY;

      if (filter === FriendFilterKind.BLOCKED && !blocked) {
        continue;
      }
      if (filter !== FriendFilterKind.BLOCKED && blocked) {
        continue;
      }
      if (filter === FriendFilterKind.ONLINE && !isOnline) {
        continue;
      }
      if (filter === FriendFilterKind.INTIMATE && !intimate) {
        continue;
      }

      const disp: string = contactDisplayName(f);
      if (
        q.length > 0 &&
        !disp.toLowerCase().includes(q) &&
        !f.userId.toLowerCase().includes(q) &&
        !(f.account ?? '').toLowerCase().includes(q)
      ) {
        continue;
      }
      const subText: string = (f.signature ?? '').trim().length > 0
        ? (f.signature ?? '').trim()
        : (f.departmentName.trim().length > 0 ? f.departmentName : f.userId);
      next.push({
        key: `friend:${f.userId}`,
        kind: ChannelFriendRowKind.FRIEND,
        userId: f.userId,
        displayName: disp,
        subtitle: subText,
        faceUrl: resolveChannelMediaUrl(f.faceUrl),
        presenceStatus: status === UserPresenceStatus.UNKNOWN ? UserPresenceStatus.OFFLINE : status,
        isIntimate: intimate,
        isBlocked: blocked,
        canPullToVoice: canPullToVoice && !blocked,
        requestId: '',
        requestGreeting: '',
        requestStatus: FriendRequestStatus.ACCEPTED
      });
    }
    this.updateItems(next, channelFriendRowKey, channelFriendRowSameContent, channelFriendRowRenderKey);
  }
}

/**
 * Flattened Guild Text + Voice channel tree MVD model supporting true O(k) partial incremental
 * expand/collapse of nested voice channel participants via insertRange / removeRange + setItemAt
 * without rebuilding the entire tree.
 */
export class FlattenedChannelTreeLazyModel extends CohavoraLazyDataSource<FlattenedChannelTreeNode> {
  private activeGuildId: string = '';
  private textSectionCollapsed: boolean = false;
  private voiceSectionCollapsed: boolean = false;
  private readonly collapsedCategories: Set<string> = new Set<string>();
  private readonly collapsedVoiceChannels: Set<string> = new Set<string>();
  private readonly voiceMembersByChannel: Map<string, Array<VoiceMemberState>> =
    new Map<string, Array<VoiceMemberState>>();
  private speakingIds: Set<string> = new Set<string>();
  private cachedTextChannels: Array<GuildChannel> = [];
  private cachedVoiceChannels: Array<GuildChannel> = [];

  public static findEarliestFiniteMuteExpiryMs(
    guilds: Array<GuildSnapshot>,
    nowMs: number = Date.now()
  ): number {
    let earliest: number = 0;
    for (let i: number = 0; i < guilds.length; i++) {
      const g: GuildSnapshot = guilds[i];
      if (g.muteUntilMs > nowMs && (earliest === 0 || g.muteUntilMs < earliest)) {
        earliest = g.muteUntilMs;
      }
      for (let j: number = 0; j < g.channels.length; j++) {
        const chMute: number = g.channels[j].muteUntilMs;
        if (chMute > nowMs && (earliest === 0 || chMute < earliest)) {
          earliest = chMute;
        }
      }
    }
    return earliest;
  }

  public isVoiceChannelCollapsed(channelId: string): boolean {
    return this.collapsedVoiceChannels.has(channelId);
  }

  public syncGuildTree(
    guild: GuildSnapshot | null,
    localUserId: string,
    selectedChannelId: string,
    activeVoiceChannelId: string,
    speakingUserIds: Set<string>,
    textSectionTitle: string,
    voiceSectionTitle: string,
    searchQuery: string = '',
    nowMs: number = Date.now()
  ): void {
    if (guild === null) {
      this.activeGuildId = '';
      this.collapsedCategories.clear();
      this.voiceMembersByChannel.clear();
      this.cachedTextChannels = [];
      this.cachedVoiceChannels = [];
      this.updateItems([], channelTreeNodeKey, channelTreeNodeSameContent, channelTreeNodeRenderKey);
      return;
    }

    if (this.activeGuildId !== guild.guildId) {
      this.activeGuildId = guild.guildId;
      this.textSectionCollapsed = false;
      this.voiceSectionCollapsed = false;
      this.collapsedCategories.clear();
      this.collapsedVoiceChannels.clear();
      for (let i: number = 0; i < guild.channels.length; i++) {
        const ch: GuildChannel = guild.channels[i];
        if (ch.kind === 'category' && ch.collapsed) {
          this.collapsedCategories.add(ch.channelId);
        } else if (ch.kind === 'voice' && ch.collapsed) {
          this.collapsedVoiceChannels.add(ch.channelId);
        }
      }
    }

    this.speakingIds = new Set<string>();
    speakingUserIds.forEach((uid: string): void => {
      this.speakingIds.add(uid);
    });

    const isOwner: boolean = guild.ownerUserId.length > 0 && guild.ownerUserId === localUserId;
    const canManageText: boolean = hasGuildPermission(guild.myPermissions, isOwner, GUILD_PERM_MANAGE_TEXT_CH);
    const canManageVoice: boolean = hasGuildPermission(guild.myPermissions, isOwner, GUILD_PERM_MANAGE_VOICE_CH);

    const categories: Array<GuildChannel> = [];
    const textChs: Array<GuildChannel> = [];
    const voiceChs: Array<GuildChannel> = [];
    for (let i: number = 0; i < guild.channels.length; i++) {
      const ch: GuildChannel = guild.channels[i];
      if (ch.kind === 'category') {
        categories.push(copyGuildChannel(ch));
      } else if (ch.kind === 'voice') {
        voiceChs.push(copyGuildChannel(ch));
      } else if (ch.kind === 'text') {
        textChs.push(copyGuildChannel(ch));
      }
    }
    const compareChannels = (a: GuildChannel, b: GuildChannel): number => {
      if (a.position !== b.position) {
        return a.position - b.position;
      }
      return a.channelId.localeCompare(b.channelId);
    };
    categories.sort(compareChannels);
    textChs.sort(compareChannels);
    voiceChs.sort(compareChannels);
    this.cachedTextChannels = textChs;
    this.cachedVoiceChannels = voiceChs;

    this.voiceMembersByChannel.clear();
    for (let i: number = 0; i < guild.voiceStates.length; i++) {
      const vs: VoiceMemberState = copyVoiceMemberState(guild.voiceStates[i]);
      let bucket: Array<VoiceMemberState> | undefined = this.voiceMembersByChannel.get(vs.channelId);
      if (bucket === undefined) {
        bucket = [];
        this.voiceMembersByChannel.set(vs.channelId, bucket);
      }
      bucket.push(vs);
    }
    this.voiceMembersByChannel.forEach((list: Array<VoiceMemberState>): void => {
      list.sort((a: VoiceMemberState, b: VoiceMemberState): number => a.joinedAtMs - b.joinedAtMs);
    });

    const q: string = searchQuery.trim().toLowerCase();
    const rows: Array<FlattenedChannelTreeNode> = [];

    if (categories.length === 0) {
      rows.push(this.buildSectionHeaderNode(
        `hdr:text:${guild.guildId}`,
        ChannelTreeRowKind.TEXT_SECTION_HEADER,
        guild.guildId,
        textSectionTitle,
        this.textSectionCollapsed,
        canManageText,
        '',
        'text'
      ));
      if (!this.textSectionCollapsed) {
        this.appendTextChannelRows(rows, guild.guildId, textChs, selectedChannelId, canManageText, q, nowMs);
      }

      rows.push(this.buildSectionHeaderNode(
        `hdr:voice:${guild.guildId}`,
        ChannelTreeRowKind.VOICE_SECTION_HEADER,
        guild.guildId,
        voiceSectionTitle,
        this.voiceSectionCollapsed,
        canManageVoice,
        '',
        'voice'
      ));
      if (!this.voiceSectionCollapsed) {
        this.appendVoiceChannelRows(
          rows,
          guild.guildId,
          voiceChs,
          selectedChannelId,
          activeVoiceChannelId,
          canManageVoice,
          q,
          nowMs
        );
      }

      this.updateItems(rows, channelTreeNodeKey, channelTreeNodeSameContent, channelTreeNodeRenderKey);
      return;
    }

    const placedIds: Set<string> = new Set<string>();
    for (let cIdx: number = 0; cIdx < categories.length; cIdx++) {
      const cat: GuildChannel = categories[cIdx];
      const catTexts: Array<GuildChannel> = [];
      const catVoices: Array<GuildChannel> = [];
      for (let i: number = 0; i < textChs.length; i++) {
        if (textChs[i].parentId === cat.channelId) {
          catTexts.push(textChs[i]);
          placedIds.add(textChs[i].channelId);
        }
      }
      for (let i: number = 0; i < voiceChs.length; i++) {
        if (voiceChs[i].parentId === cat.channelId) {
          catVoices.push(voiceChs[i]);
          placedIds.add(voiceChs[i].channelId);
        }
      }

      const isVoiceCategory: boolean = catVoices.length > 0 && catTexts.length === 0;
      const catCollapsed: boolean = q.length === 0 && this.collapsedCategories.has(cat.channelId);
      const childRows: Array<FlattenedChannelTreeNode> = [];
      if (!catCollapsed) {
        this.appendTextChannelRows(childRows, guild.guildId, catTexts, selectedChannelId, canManageText, q, nowMs);
        this.appendVoiceChannelRows(
          childRows,
          guild.guildId,
          catVoices,
          selectedChannelId,
          activeVoiceChannelId,
          canManageVoice,
          q,
          nowMs
        );
      }
      if (q.length > 0 && childRows.length === 0 && !cat.name.toLowerCase().includes(q)) {
        continue;
      }

      rows.push(this.buildSectionHeaderNode(
        `hdr:cat:${cat.channelId}`,
        ChannelTreeRowKind.CATEGORY_HEADER,
        guild.guildId,
        cat.name,
        catCollapsed,
        isVoiceCategory ? canManageVoice : canManageText,
        cat.channelId,
        isVoiceCategory ? 'voice' : 'text'
      ));
      for (let rIdx: number = 0; rIdx < childRows.length; rIdx++) {
        rows.push(childRows[rIdx]);
      }
    }

    const orphanTexts: Array<GuildChannel> = [];
    for (let i: number = 0; i < textChs.length; i++) {
      if (!placedIds.has(textChs[i].channelId)) {
        orphanTexts.push(textChs[i]);
      }
    }
    const orphanVoices: Array<GuildChannel> = [];
    for (let i: number = 0; i < voiceChs.length; i++) {
      if (!placedIds.has(voiceChs[i].channelId)) {
        orphanVoices.push(voiceChs[i]);
      }
    }

    if (orphanTexts.length > 0 || textChs.length === 0) {
      rows.push(this.buildSectionHeaderNode(
        `hdr:text:${guild.guildId}`,
        ChannelTreeRowKind.TEXT_SECTION_HEADER,
        guild.guildId,
        textSectionTitle,
        this.textSectionCollapsed,
        canManageText,
        '',
        'text'
      ));
      if (!this.textSectionCollapsed) {
        this.appendTextChannelRows(rows, guild.guildId, orphanTexts, selectedChannelId, canManageText, q, nowMs);
      }
    }

    if (orphanVoices.length > 0 || voiceChs.length === 0) {
      rows.push(this.buildSectionHeaderNode(
        `hdr:voice:${guild.guildId}`,
        ChannelTreeRowKind.VOICE_SECTION_HEADER,
        guild.guildId,
        voiceSectionTitle,
        this.voiceSectionCollapsed,
        canManageVoice,
        '',
        'voice'
      ));
      if (!this.voiceSectionCollapsed) {
        this.appendVoiceChannelRows(
          rows,
          guild.guildId,
          orphanVoices,
          selectedChannelId,
          activeVoiceChannelId,
          canManageVoice,
          q,
          nowMs
        );
      }
    }

    this.updateItems(rows, channelTreeNodeKey, channelTreeNodeSameContent, channelTreeNodeRenderKey);
  }

  private appendTextChannelRows(
    rows: Array<FlattenedChannelTreeNode>,
    guildId: string,
    textChs: Array<GuildChannel>,
    selectedChannelId: string,
    canManageText: boolean,
    q: string,
    nowMs: number
  ): void {
    for (let i: number = 0; i < textChs.length; i++) {
      const ch: GuildChannel = textChs[i];
      if (q.length > 0 && !ch.name.toLowerCase().includes(q) && !ch.lastMsgPreview.toLowerCase().includes(q)) {
        continue;
      }
      const chMuted: boolean = BusinessNativeBridge.guildIsDndMutedAt(ch.muteUntilMs, nowMs);
      rows.push({
        key: `tch:${ch.channelId}`,
        kind: ChannelTreeRowKind.TEXT_CHANNEL,
        guildId: guildId,
        channelId: ch.channelId,
        name: ch.name,
        topic: ch.topic,
        lastMsgPreview: ch.lastMsgPreview,
        unreadCount: chMuted ? 0 : Math.max(0, ch.unreadCount),
        followed: ch.followed,
        dndMuted: chMuted,
        collapsed: false,
        selected: ch.channelId === selectedChannelId,
        connectedHere: false,
        canCreateInSection: false,
        canManageChannel: canManageText,
        liveActive: false,
        memberCount: 0,
        userLimit: 0,
        bitrateKbps: 0,
        memberUserId: '',
        memberNickname: '',
        memberAvatarColor: '',
        memberRoleBadge: '',
        memberSelfMuted: false,
        memberSelfDeafened: false,
        memberServerMuted: false,
        memberScreenSharing: false,
        memberCameraOn: false,
        memberSpeaking: false
      });
    }
  }

  private appendVoiceChannelRows(
    rows: Array<FlattenedChannelTreeNode>,
    guildId: string,
    voiceChs: Array<GuildChannel>,
    selectedChannelId: string,
    activeVoiceChannelId: string,
    canManageVoice: boolean,
    q: string,
    nowMs: number
  ): void {
    for (let i: number = 0; i < voiceChs.length; i++) {
      const vch: GuildChannel = voiceChs[i];
      const members: Array<VoiceMemberState> = this.voiceMembersByChannel.get(vch.channelId) ?? [];
      let matchesMember: boolean = false;
      if (q.length > 0) {
        for (let m: number = 0; m < members.length; m++) {
          if (members[m].nickname.toLowerCase().includes(q)) {
            matchesMember = true;
            break;
          }
        }
        if (!vch.name.toLowerCase().includes(q) && !matchesMember) {
          continue;
        }
      }
      let hasLiveStream: boolean = members.length > 0;
      for (let m: number = 0; m < members.length; m++) {
        if (members[m].screenSharing || members[m].cameraOn) {
          hasLiveStream = true;
          break;
        }
      }
      const isCollapsed: boolean = q.length === 0 && this.collapsedVoiceChannels.has(vch.channelId);
      const vMuted: boolean = BusinessNativeBridge.guildIsDndMutedAt(vch.muteUntilMs, nowMs);
      rows.push({
        key: `vch:${vch.channelId}`,
        kind: ChannelTreeRowKind.VOICE_CHANNEL,
        guildId: guildId,
        channelId: vch.channelId,
        name: vch.name,
        topic: vch.topic,
        lastMsgPreview: '',
        unreadCount: 0,
        followed: vch.followed,
        dndMuted: vMuted,
        collapsed: isCollapsed,
        selected: vch.channelId === selectedChannelId,
        connectedHere: activeVoiceChannelId === vch.channelId,
        canCreateInSection: false,
        canManageChannel: canManageVoice,
        liveActive: hasLiveStream,
        memberCount: members.length,
        userLimit: vch.userLimit,
        bitrateKbps: vch.bitrateKbps > 0 ? vch.bitrateKbps : 64,
        memberUserId: '',
        memberNickname: '',
        memberAvatarColor: '',
        memberRoleBadge: '',
        memberSelfMuted: false,
        memberSelfDeafened: false,
        memberServerMuted: false,
        memberScreenSharing: false,
        memberCameraOn: false,
        memberSpeaking: false
      });

      if (!isCollapsed) {
        for (let m: number = 0; m < members.length; m++) {
          rows.push(this.buildVoiceMemberNode(guildId, vch.channelId, members[m]));
        }
      }
    }
  }

  /**
   * Single-click voice channel collapse/expand: performs strictly localized incremental
   * insertRange / removeRange + setItemAt on CohavoraLazyDataSource without rebuilding the table.
   */
  public toggleVoiceChannelCollapsedIncremental(channelId: string): boolean {
    const cleanId: string = channelId.trim();
    if (cleanId.length === 0) {
      return false;
    }
    const snap: Array<FlattenedChannelTreeNode> = this.getAllSnapshot();
    let rowIdx: number = -1;
    for (let i: number = 0; i < snap.length; i++) {
      if (snap[i].kind === ChannelTreeRowKind.VOICE_CHANNEL && snap[i].channelId === cleanId) {
        rowIdx = i;
        break;
      }
    }
    if (rowIdx < 0) {
      return false;
    }
    const currentRow: FlattenedChannelTreeNode = snap[rowIdx];
    const nextCollapsed: boolean = !currentRow.collapsed;
    if (nextCollapsed) {
      this.collapsedVoiceChannels.add(cleanId);
    } else {
      this.collapsedVoiceChannels.delete(cleanId);
    }

    const updatedHeader: FlattenedChannelTreeNode = copyFlattenedTreeNode(currentRow);
    updatedHeader.collapsed = nextCollapsed;
    this.setItemAt(rowIdx, updatedHeader, channelTreeNodeRenderKey(updatedHeader));

    if (nextCollapsed) {
      let childCount: number = 0;
      for (let k: number = rowIdx + 1; k < snap.length; k++) {
        if (snap[k].kind === ChannelTreeRowKind.VOICE_MEMBER && snap[k].channelId === cleanId) {
          childCount += 1;
        } else {
          break;
        }
      }
      if (childCount > 0) {
        this.removeRange(rowIdx + 1, childCount);
      }
    } else {
      const members: Array<VoiceMemberState> = this.voiceMembersByChannel.get(cleanId) ?? [];
      if (members.length > 0) {
        const memberRows: Array<FlattenedChannelTreeNode> = [];
        for (let m: number = 0; m < members.length; m++) {
          memberRows.push(this.buildVoiceMemberNode(currentRow.guildId, cleanId, members[m]));
        }
        this.insertRange(rowIdx + 1, memberRows, channelTreeNodeRenderKey);
      }
    }
    return nextCollapsed;
  }

  public toggleSectionCollapsed(kind: ChannelTreeRowKind, sectionChannelId: string = ''): boolean {
    if (kind === ChannelTreeRowKind.CATEGORY_HEADER) {
      const cleanCatId: string = sectionChannelId.trim();
      if (cleanCatId.length === 0) {
        return false;
      }
      if (this.collapsedCategories.has(cleanCatId)) {
        this.collapsedCategories.delete(cleanCatId);
        return false;
      }
      this.collapsedCategories.add(cleanCatId);
      return true;
    }
    if (kind === ChannelTreeRowKind.TEXT_SECTION_HEADER) {
      this.textSectionCollapsed = !this.textSectionCollapsed;
      return this.textSectionCollapsed;
    }
    if (kind === ChannelTreeRowKind.VOICE_SECTION_HEADER) {
      this.voiceSectionCollapsed = !this.voiceSectionCollapsed;
      return this.voiceSectionCollapsed;
    }
    return false;
  }

  private buildSectionHeaderNode(
    key: string,
    kind: ChannelTreeRowKind,
    guildId: string,
    title: string,
    collapsed: boolean,
    canCreate: boolean,
    channelId: string = '',
    createKindHint: string = 'text'
  ): FlattenedChannelTreeNode {
    return {
      key: key,
      kind: kind,
      guildId: guildId,
      channelId: channelId,
      name: title,
      topic: createKindHint,
      lastMsgPreview: '',
      unreadCount: 0,
      followed: false,
      dndMuted: false,
      collapsed: collapsed,
      selected: false,
      connectedHere: false,
      canCreateInSection: canCreate,
      canManageChannel: false,
      liveActive: false,
      memberCount: 0,
      userLimit: 0,
      bitrateKbps: 0,
      memberUserId: '',
      memberNickname: '',
      memberAvatarColor: '',
      memberRoleBadge: '',
      memberSelfMuted: false,
      memberSelfDeafened: false,
      memberServerMuted: false,
      memberScreenSharing: false,
      memberCameraOn: false,
      memberSpeaking: false
    };
  }

  private buildVoiceMemberNode(
    guildId: string,
    channelId: string,
    vs: VoiceMemberState
  ): FlattenedChannelTreeNode {
    const isSpeaking: boolean =
      !vs.selfMuted && !vs.serverMuted && !vs.selfDeafened && this.speakingIds.has(vs.userId);
    return {
      key: `vmem:${channelId}:${vs.userId}`,
      kind: ChannelTreeRowKind.VOICE_MEMBER,
      guildId: guildId,
      channelId: channelId,
      name: vs.nickname.trim().length > 0 ? vs.nickname : vs.userId,
      topic: '',
      lastMsgPreview: '',
      unreadCount: 0,
      followed: false,
      dndMuted: false,
      collapsed: false,
      selected: false,
      connectedHere: false,
      canCreateInSection: false,
      canManageChannel: false,
      liveActive: vs.screenSharing || vs.cameraOn,
      memberCount: 0,
      userLimit: 0,
      bitrateKbps: 0,
      memberUserId: vs.userId,
      memberNickname: vs.nickname.trim().length > 0 ? vs.nickname : vs.userId,
      memberAvatarColor: vs.avatarColor,
      memberRoleBadge: vs.roleBadge,
      memberSelfMuted: vs.selfMuted,
      memberSelfDeafened: vs.selfDeafened,
      memberServerMuted: vs.serverMuted,
      memberScreenSharing: vs.screenSharing,
      memberCameraOn: vs.cameraOn,
      memberSpeaking: isSpeaking
    };
  }
}

export class ChannelMessageLazyModel extends CohavoraLazyDataSource<ChannelMessageRowItem> {
  public syncChannelMessages(
    messages: Array<ChannelMessage>,
    localUserId: string,
    canManageAllMessages: boolean,
    activeVoiceChannelId: string
  ): void {
    const sorted: Array<ChannelMessage> = [];
    for (let i: number = 0; i < messages.length; i++) {
      sorted.push(messages[i]);
    }
    sorted.sort((a: ChannelMessage, b: ChannelMessage): number => a.seq - b.seq);

    const rows: Array<ChannelMessageRowItem> = [];
    let lastDate: string = '';
    for (let i: number = 0; i < sorted.length; i++) {
      const m: ChannelMessage = sorted[i];
      const dStr: string = formatDateYmd(m.createdAtMs);
      if (dStr.length > 0 && dStr !== lastDate) {
        lastDate = dStr;
        rows.push({
          key: `date:${m.channelId}:${dStr}`,
          rowKind: ChannelMessageRowKind.DATE_DIVIDER,
          dateLabel: dStr,
          messageId: '',
          guildId: m.guildId,
          channelId: m.channelId,
          seq: 0,
          viewerUserId: localUserId,
          senderUserId: '',
          senderNickname: '',
          senderRoleColor: '',
          senderAvatarUrl: '',
          isOwnMessage: false,
          canManageMessage: false,
          msgKind: '',
          content: '',
          imageUrl: '',
          imageWidth: 0,
          imageHeight: 0,
          inviteGuildId: '',
          inviteChannelId: '',
          inviteChannelName: '',
          isConnectedInviteChannel: false,
          replyToId: '',
          replySenderName: '',
          replyPreview: '',
          reactions: [],
          reactionsSig: '',
          pinned: false,
          deleted: false,
          timeText: ''
        });
      }

      const isOwn: boolean = m.senderUserId === localUserId;
      const normReactions: Array<MessageReaction> = normalizeReactionsForUser(
        m.reactions,
        localUserId
      );
      rows.push({
        key: `msg:${m.messageId}`,
        rowKind: ChannelMessageRowKind.MESSAGE,
        dateLabel: dStr,
        messageId: m.messageId,
        guildId: m.guildId,
        channelId: m.channelId,
        seq: m.seq,
        viewerUserId: localUserId,
        senderUserId: m.senderUserId,
        senderNickname: m.senderNickname.trim().length > 0 ? m.senderNickname : m.senderUserId,
        senderRoleColor: m.senderRoleColor,
        senderAvatarUrl: resolveChannelMediaUrl(m.senderAvatarUrl ?? ''),
        isOwnMessage: isOwn,
        canManageMessage: isOwn || canManageAllMessages,
        msgKind: m.kind,
        content: m.content,
        imageUrl: resolveChannelMediaUrl(m.imageUrl ?? ''),
        imageWidth: m.imageWidth ?? 0,
        imageHeight: m.imageHeight ?? 0,
        inviteGuildId: m.guildId,
        inviteChannelId: m.inviteChannelId,
        inviteChannelName: m.inviteChannelName,
        isConnectedInviteChannel: m.inviteChannelId.length > 0 && m.inviteChannelId === activeVoiceChannelId,
        replyToId: m.replyToId,
        replySenderName: m.replySenderName,
        replyPreview: m.replyPreview,
        reactions: normReactions,
        reactionsSig: buildReactionsSignature(normReactions),
        pinned: m.pinned,
        deleted: m.deleted,
        timeText: formatClockHhMm(m.createdAtMs)
      });
    }
    this.updateItems(rows, channelMessageRowKey, channelMessageRowSameContent, channelMessageRowRenderKey);
  }

  public syncDmMessages(
    messages: Array<DmMessage>,
    localUserId: string,
    activeVoiceChannelId: string
  ): void {
    const sorted: Array<DmMessage> = [];
    for (let i: number = 0; i < messages.length; i++) {
      sorted.push(messages[i]);
    }
    sorted.sort((a: DmMessage, b: DmMessage): number => a.seq - b.seq);

    const rows: Array<ChannelMessageRowItem> = [];
    let lastDate: string = '';
    for (let i: number = 0; i < sorted.length; i++) {
      const m: DmMessage = sorted[i];
      const dStr: string = formatDateYmd(m.createdAtMs);
      if (dStr.length > 0 && dStr !== lastDate) {
        lastDate = dStr;
        rows.push({
          key: `dmdate:${m.threadId}:${dStr}`,
          rowKind: ChannelMessageRowKind.DATE_DIVIDER,
          dateLabel: dStr,
          messageId: '',
          guildId: '',
          channelId: m.threadId,
          seq: 0,
          viewerUserId: localUserId,
          senderUserId: '',
          senderNickname: '',
          senderRoleColor: '',
          senderAvatarUrl: '',
          isOwnMessage: false,
          canManageMessage: false,
          msgKind: '',
          content: '',
          imageUrl: '',
          imageWidth: 0,
          imageHeight: 0,
          inviteGuildId: '',
          inviteChannelId: '',
          inviteChannelName: '',
          isConnectedInviteChannel: false,
          replyToId: '',
          replySenderName: '',
          replyPreview: '',
          reactions: [],
          reactionsSig: '',
          pinned: false,
          deleted: false,
          timeText: ''
        });
      }

      const isOwn: boolean = m.senderUserId === localUserId;
      const normDmReactions: Array<MessageReaction> = normalizeReactionsForUser(
        m.reactions,
        localUserId
      );
      rows.push({
        key: `dmmsg:${m.messageId}`,
        rowKind: ChannelMessageRowKind.MESSAGE,
        dateLabel: dStr,
        messageId: m.messageId,
        guildId: m.inviteGuildId,
        channelId: m.threadId,
        seq: m.seq,
        viewerUserId: localUserId,
        senderUserId: m.senderUserId,
        senderNickname: m.senderNickname.trim().length > 0 ? m.senderNickname : m.senderUserId,
        senderRoleColor: '',
        senderAvatarUrl: resolveChannelMediaUrl(m.senderAvatarUrl ?? ''),
        isOwnMessage: isOwn,
        canManageMessage: false,
        msgKind: m.kind,
        content: m.content,
        imageUrl: resolveChannelMediaUrl(m.imageUrl ?? ''),
        imageWidth: m.imageWidth ?? 0,
        imageHeight: m.imageHeight ?? 0,
        inviteGuildId: m.inviteGuildId,
        inviteChannelId: m.inviteChannelId,
        inviteChannelName: m.inviteChannelName,
        isConnectedInviteChannel: m.inviteChannelId.length > 0 && m.inviteChannelId === activeVoiceChannelId,
        replyToId: m.replyToId,
        replySenderName: '',
        replyPreview: m.replyPreview,
        reactions: normDmReactions,
        reactionsSig: buildReactionsSignature(normDmReactions),
        pinned: false,
        deleted: false,
        timeText: formatClockHhMm(m.createdAtMs)
      });
    }
    this.updateItems(rows, channelMessageRowKey, channelMessageRowSameContent, channelMessageRowRenderKey);
  }
}

export class GuildMemberRosterLazyModel extends CohavoraLazyDataSource<GuildMemberRosterRowItem> {
  public syncRoster(
    members: Array<GuildMember>,
    langCode: string,
    localVolumeOf: (userId: string) => number,
    localMutedOf: (userId: string) => boolean
  ): void {
    const onlineList: Array<GuildMember> = [];
    const offlineList: Array<GuildMember> = [];
    for (let i: number = 0; i < members.length; i++) {
      if (members[i].online) {
        onlineList.push(members[i]);
      } else {
        offlineList.push(members[i]);
      }
    }

    const rows: Array<GuildMemberRosterRowItem> = [];
    if (onlineList.length > 0) {
      rows.push({
        key: 'roster:hdr:online',
        kind: GuildRosterRowKind.GROUP_HEADER,
        groupTitle: ChannelStrings.fmt('ch_roster_online_group', langCode, onlineList.length),
        userId: '',
        nickname: '',
        signature: '',
        avatarColor: '',
        avatarUrl: '',
        roleBadge: '',
        roleColor: '',
        isOwner: false,
        online: true,
        presenceStatus: UserPresenceStatus.ONLINE,
        activeChannelId: '',
        activeChannelName: '',
        screenSharing: false,
        selfMuted: false,
        selfDeafened: false,
        locallyMuted: false,
        localVolumePct: 100
      });
      for (let i: number = 0; i < onlineList.length; i++) {
        rows.push(this.buildMemberRow(onlineList[i], localVolumeOf, localMutedOf));
      }
    }

    if (offlineList.length > 0) {
      rows.push({
        key: 'roster:hdr:offline',
        kind: GuildRosterRowKind.GROUP_HEADER,
        groupTitle: ChannelStrings.fmt('ch_roster_offline_group', langCode, offlineList.length),
        userId: '',
        nickname: '',
        signature: '',
        avatarColor: '',
        avatarUrl: '',
        roleBadge: '',
        roleColor: '',
        isOwner: false,
        online: false,
        presenceStatus: UserPresenceStatus.OFFLINE,
        activeChannelId: '',
        activeChannelName: '',
        screenSharing: false,
        selfMuted: false,
        selfDeafened: false,
        locallyMuted: false,
        localVolumePct: 100
      });
      for (let i: number = 0; i < offlineList.length; i++) {
        rows.push(this.buildMemberRow(offlineList[i], localVolumeOf, localMutedOf));
      }
    }

    this.updateItems(rows, guildRosterRowKey, guildRosterRowSameContent, guildRosterRowRenderKey);
  }

  private buildMemberRow(
    m: GuildMember,
    localVolumeOf: (userId: string) => number,
    localMutedOf: (userId: string) => boolean
  ): GuildMemberRosterRowItem {
    let status: UserPresenceStatus = m.online ? UserPresenceStatus.ONLINE : UserPresenceStatus.OFFLINE;
    const rawPres: string = m.presenceStatus.toLowerCase();
    if (rawPres === 'in_meeting') {
      status = UserPresenceStatus.IN_MEETING;
    } else if (rawPres === 'away' || rawPres === 'busy') {
      status = UserPresenceStatus.BUSY;
    }
    return {
      key: `roster:mem:${m.userId}`,
      kind: GuildRosterRowKind.MEMBER,
      groupTitle: '',
      userId: m.userId,
      nickname: m.nickname.trim().length > 0 ? m.nickname : m.userId,
      signature: m.signature,
      avatarColor: m.avatarColor,
      avatarUrl: resolveChannelMediaUrl(m.avatarUrl ?? ''),
      roleBadge: m.roleBadge,
      roleColor: m.roleColor,
      isOwner: m.isOwner,
      online: m.online,
      presenceStatus: status,
      activeChannelId: m.activeChannelId,
      activeChannelName: m.activeChannelName,
      screenSharing: m.screenSharing,
      selfMuted: m.selfMuted,
      selfDeafened: m.selfDeafened,
      locallyMuted: localMutedOf(m.userId),
      localVolumePct: localVolumeOf(m.userId)
    };
  }
}

export class VoiceStageMembersLazyModel extends CohavoraLazyDataSource<VoiceStageMemberCardItem> {
  public syncStageMembers(
    voiceStates: Array<VoiceMemberState>,
    localUserId: string,
    speakingIds: Set<string>,
    selectedFocusUserId: string,
    localVolumeOf: (userId: string) => number,
    localMutedOf: (userId: string) => boolean
  ): void {
    const items: Array<VoiceStageMemberCardItem> = [];
    for (let i: number = 0; i < voiceStates.length; i++) {
      const vs: VoiceMemberState = voiceStates[i];
      const isSpeaking: boolean =
        !vs.selfMuted && !vs.serverMuted && !vs.selfDeafened && speakingIds.has(vs.userId);
      items.push({
        userId: vs.userId,
        nickname: vs.nickname.trim().length > 0 ? vs.nickname : vs.userId,
        avatarColor: vs.avatarColor,
        roleBadge: vs.roleBadge,
        isLocal: vs.userId === localUserId,
        speaking: isSpeaking,
        selfMuted: vs.selfMuted,
        selfDeafened: vs.selfDeafened,
        serverMuted: vs.serverMuted,
        screenSharing: vs.screenSharing,
        cameraOn: vs.cameraOn,
        locallyMuted: localMutedOf(vs.userId),
        localVolumePct: localVolumeOf(vs.userId),
        selectedForStage: vs.userId === selectedFocusUserId
      });
    }
    this.updateItems(items, stageMemberCardKey, stageMemberCardSameContent, stageMemberCardRenderKey);
  }
}

export class TemplateCardsLazyModel extends CohavoraLazyDataSource<TemplateCardRowItem> {
  public syncTemplates(templates: Array<GuildTemplateItem>, selectedKey: string): void {
    const items: Array<TemplateCardRowItem> = [];
    for (let i: number = 0; i < templates.length; i++) {
      const t: GuildTemplateItem = templates[i];
      items.push({
        key: t.key,
        name: t.name,
        description: t.description,
        iconText: t.iconText,
        iconColor: t.iconColor,
        selected: t.key === selectedKey
      });
    }
    this.updateItems(items, templateCardKey, templateCardSameContent, templateCardRenderKey);
  }
}

export class TemplatePreviewLazyModel extends CohavoraLazyDataSource<TemplatePreviewRowItem> {
  public syncTemplateBlueprint(
    template: GuildTemplateItem | null,
    langCode: string
  ): void {
    if (template === null) {
      this.updateItems([], templatePreviewRowKey, templatePreviewRowSameContent, templatePreviewRowRenderKey);
      return;
    }
    const rows: Array<TemplatePreviewRowItem> = [];
    if (template.textChannels.length > 0) {
      rows.push({
        key: `tpl:${template.key}:hdr:text`,
        kind: TemplatePreviewRowKind.SECTION_HEADER,
        title: ChannelStrings.tr('ch_wizard_preview_text_group', langCode),
        subtitle: '',
        badgeText: `${template.textChannels.length}`,
        accentColorHex: '',
        isVoice: false
      });
      for (let i: number = 0; i < template.textChannels.length; i++) {
        const ch: GuildTemplateChannelPreview = template.textChannels[i];
        rows.push({
          key: `tpl:${template.key}:tch:${i}:${ch.name}`,
          kind: TemplatePreviewRowKind.CHANNEL_ITEM,
          title: `# ${ch.name}`,
          subtitle: ch.topic,
          badgeText: ch.category,
          accentColorHex: template.iconColor,
          isVoice: false
        });
      }
    }

    if (template.voiceChannels.length > 0) {
      rows.push({
        key: `tpl:${template.key}:hdr:voice`,
        kind: TemplatePreviewRowKind.SECTION_HEADER,
        title: ChannelStrings.tr('ch_wizard_preview_voice_group', langCode),
        subtitle: '',
        badgeText: `${template.voiceChannels.length}`,
        accentColorHex: '',
        isVoice: true
      });
      for (let i: number = 0; i < template.voiceChannels.length; i++) {
        const vch: GuildTemplateChannelPreview = template.voiceChannels[i];
        const capStr: string = vch.userLimit > 0 ? `${vch.userLimit}` : '50';
        rows.push({
          key: `tpl:${template.key}:vch:${i}:${vch.name}`,
          kind: TemplatePreviewRowKind.CHANNEL_ITEM,
          title: vch.name,
          subtitle: vch.topic,
          badgeText: `${capStr} · ${vch.bitrateKbps > 0 ? vch.bitrateKbps : 64}kbps`,
          accentColorHex: '#22C55E',
          isVoice: true
        });
      }
    }

    if (template.managementRoles.length > 0) {
      rows.push({
        key: `tpl:${template.key}:hdr:roles`,
        kind: TemplatePreviewRowKind.SECTION_HEADER,
        title: ChannelStrings.tr('ch_wizard_preview_roles_group', langCode),
        subtitle: '',
        badgeText: `${template.managementRoles.length}`,
        accentColorHex: '',
        isVoice: false
      });
      for (let i: number = 0; i < template.managementRoles.length; i++) {
        const role: GuildManagementRoleSpec = template.managementRoles[i];
        rows.push({
          key: `tpl:${template.key}:role:${role.key}`,
          kind: TemplatePreviewRowKind.ROLE_ITEM,
          title: role.name,
          subtitle: role.description,
          badgeText: role.key,
          accentColorHex: role.colorHex,
          isVoice: false
        });
      }
    }

    this.updateItems(rows, templatePreviewRowKey, templatePreviewRowSameContent, templatePreviewRowRenderKey);
  }
}

export class RoleOptionsLazyModel extends CohavoraLazyDataSource<RoleOptionRowItem> {
  public syncRoles(
    guildRoles: Array<GuildRole>,
    selectedRoleIds: Set<string>,
    canEditRoles: boolean
  ): void {
    const items: Array<RoleOptionRowItem> = [];
    for (let i: number = 0; i < guildRoles.length; i++) {
      const r: GuildRole = guildRoles[i];
      if (r.key === 'owner') {
        continue;
      }
      items.push({
        roleId: r.roleId,
        roleKey: r.key,
        name: r.name,
        colorHex: r.colorHex.trim().length > 0 ? r.colorHex : '#10B981',
        checked: selectedRoleIds.has(r.roleId),
        editable: canEditRoles && r.key !== 'member'
      });
    }
    this.updateItems(items, roleOptionRowKey, roleOptionRowSameContent, roleOptionRowRenderKey);
  }
}

export class QuickSwitcherLazyModel extends CohavoraLazyDataSource<QuickSwitcherRowItem> {
  public syncTargets(
    guilds: Array<GuildSnapshot>,
    dmThreads: Array<DmThread>,
    query: string,
    friendsHomeTitle: string
  ): void {
    const q: string = query.trim().toLowerCase();
    const items: Array<QuickSwitcherRowItem> = [];

    if (q.length === 0 || friendsHomeTitle.toLowerCase().includes(q)) {
      items.push({
        key: 'qs:friends_home',
        targetKind: QuickSwitcherTargetKind.FRIENDS_HOME,
        guildId: '',
        channelId: '',
        threadId: '',
        peerUserId: '',
        title: friendsHomeTitle,
        subtitle: 'DM',
        badgeText: 'DM'
      });
    }

    for (let gIdx: number = 0; gIdx < guilds.length; gIdx++) {
      const g: GuildSnapshot = guilds[gIdx];
      if (q.length === 0 || g.name.toLowerCase().includes(q) || g.guildId.toLowerCase().includes(q)) {
        items.push({
          key: `qs:guild:${g.guildId}`,
          targetKind: QuickSwitcherTargetKind.GUILD,
          guildId: g.guildId,
          channelId: '',
          threadId: '',
          peerUserId: '',
          title: g.name,
          subtitle: `ID: ${g.guildId}`,
          badgeText: 'SERVER'
        });
      }
      for (let cIdx: number = 0; cIdx < g.channels.length; cIdx++) {
        const ch: GuildChannel = g.channels[cIdx];
        if (ch.kind !== 'text' && ch.kind !== 'voice') {
          continue;
        }
        if (q.length > 0 && !ch.name.toLowerCase().includes(q) && !g.name.toLowerCase().includes(q)) {
          continue;
        }
        const isVoice: boolean = ch.kind === 'voice';
        items.push({
          key: `qs:ch:${g.guildId}:${ch.channelId}`,
          targetKind: isVoice ? QuickSwitcherTargetKind.VOICE_CHANNEL : QuickSwitcherTargetKind.TEXT_CHANNEL,
          guildId: g.guildId,
          channelId: ch.channelId,
          threadId: '',
          peerUserId: '',
          title: isVoice ? ch.name : `# ${ch.name}`,
          subtitle: g.name,
          badgeText: isVoice ? 'VOICE' : 'TEXT'
        });
      }
    }

    for (let dIdx: number = 0; dIdx < dmThreads.length; dIdx++) {
      const dm: DmThread = dmThreads[dIdx];
      const peerName: string = dm.peerNickname.trim().length > 0 ? dm.peerNickname : dm.peerUserId;
      if (q.length > 0 && !peerName.toLowerCase().includes(q)) {
        continue;
      }
      items.push({
        key: `qs:dm:${dm.threadId}`,
        targetKind: QuickSwitcherTargetKind.DM_THREAD,
        guildId: '',
        channelId: '',
        threadId: dm.threadId,
        peerUserId: dm.peerUserId,
        title: `@${peerName}`,
        subtitle: dm.lastPreview,
        badgeText: 'DM'
      });
    }

    this.updateItems(items, quickSwitcherRowKey, quickSwitcherRowSameContent, quickSwitcherRowRenderKey);
  }
}
