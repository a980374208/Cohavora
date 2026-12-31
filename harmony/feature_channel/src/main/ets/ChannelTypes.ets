// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  CallType,
  ChannelMessage,
  ContactUser,
  DmMessage,
  DmThread,
  FriendRequestItem,
  FriendRequestStatus,
  GuildChannel,
  GuildMember,
  GuildRole,
  MessageReaction,
  UserPresenceStatus,
  copyMessageReaction
} from 'core_model';

export const OOPZ_FLUORESCENT_GREEN: string = '#FF22C55E';
export const OOPZ_FLUORESCENT_GREEN_SOFT: string = '#2622C55E';
export const OOPZ_LIVE_RED: string = '#FFEF4444';

export enum GuildRailItemKind {
  FRIENDS_DM = 'friends_dm',
  DIVIDER = 'divider',
  GUILD = 'guild',
  ADD_GUILD = 'add_guild'
}

export interface GuildRailItem {
  key: string;
  kind: GuildRailItemKind;
  guildId: string;
  name: string;
  iconText: string;
  iconColor: string;
  active: boolean;
  connectedVoice: boolean;
  dndMuted: boolean;
  unreadCount: number;
}

export function createPlaceholderGuildRailItem(): GuildRailItem {
  return {
    key: 'placeholder',
    kind: GuildRailItemKind.DIVIDER,
    guildId: '',
    name: '',
    iconText: '',
    iconColor: '#10B981',
    active: false,
    connectedVoice: false,
    dndMuted: false,
    unreadCount: 0
  };
}

export function guildRailItemKey(item: GuildRailItem): string {
  return item.key;
}

export function guildRailItemRenderKey(item: GuildRailItem): string {
  return `${item.key}|${item.name}|${item.iconText}|${item.iconColor}|${item.active ? 1 : 0}|${item.connectedVoice ? 1 : 0}|${item.dndMuted ? 1 : 0}|${item.unreadCount}`;
}

export function guildRailItemSameContent(a: GuildRailItem, b: GuildRailItem): boolean {
  return (
    a.key === b.key &&
    a.kind === b.kind &&
    a.guildId === b.guildId &&
    a.name === b.name &&
    a.iconText === b.iconText &&
    a.iconColor === b.iconColor &&
    a.active === b.active &&
    a.connectedVoice === b.connectedVoice &&
    a.dndMuted === b.dndMuted &&
    a.unreadCount === b.unreadCount
  );
}

export enum FriendFilterKind {
  ONLINE = 'online',
  ALL = 'all',
  INTIMATE = 'intimate',
  REQUESTS = 'requests',
  BLOCKED = 'blocked'
}

export interface DmThreadRowItem {
  threadId: string;
  peerUserId: string;
  peerNickname: string;
  peerSignature: string;
  isSystem: boolean;
  systemBadge: string;
  online: boolean;
  lastPreview: string;
  lastMsgAtMs: number;
  unreadCount: number;
  selected: boolean;
}

export function createPlaceholderDmThreadRow(): DmThreadRowItem {
  return {
    threadId: '',
    peerUserId: '',
    peerNickname: '',
    peerSignature: '',
    isSystem: false,
    systemBadge: '',
    online: false,
    lastPreview: '',
    lastMsgAtMs: 0,
    unreadCount: 0,
    selected: false
  };
}

export function dmThreadRowKey(item: DmThreadRowItem): string {
  return item.threadId;
}

export function dmThreadRowRenderKey(item: DmThreadRowItem): string {
  return `${item.threadId}|${item.peerNickname}|${item.peerSignature}|${item.online ? 1 : 0}|${item.lastPreview}|${item.lastMsgAtMs}|${item.unreadCount}|${item.selected ? 1 : 0}`;
}

export function dmThreadRowSameContent(a: DmThreadRowItem, b: DmThreadRowItem): boolean {
  return (
    a.threadId === b.threadId &&
    a.peerUserId === b.peerUserId &&
    a.peerNickname === b.peerNickname &&
    a.peerSignature === b.peerSignature &&
    a.isSystem === b.isSystem &&
    a.systemBadge === b.systemBadge &&
    a.online === b.online &&
    a.lastPreview === b.lastPreview &&
    a.lastMsgAtMs === b.lastMsgAtMs &&
    a.unreadCount === b.unreadCount &&
    a.selected === b.selected
  );
}

export enum ChannelFriendRowKind {
  FRIEND = 'friend',
  REQUEST = 'request'
}

export interface ChannelFriendRowItem {
  key: string;
  kind: ChannelFriendRowKind;
  userId: string;
  displayName: string;
  subtitle: string;
  faceUrl: string;
  presenceStatus: UserPresenceStatus;
  isIntimate: boolean;
  isBlocked: boolean;
  canPullToVoice: boolean;
  requestId: string;
  requestGreeting: string;
  requestStatus: FriendRequestStatus;
}

export function createPlaceholderFriendRow(): ChannelFriendRowItem {
  return {
    key: 'placeholder',
    kind: ChannelFriendRowKind.FRIEND,
    userId: '',
    displayName: '',
    subtitle: '',
    faceUrl: '',
    presenceStatus: UserPresenceStatus.OFFLINE,
    isIntimate: false,
    isBlocked: false,
    canPullToVoice: false,
    requestId: '',
    requestGreeting: '',
    requestStatus: FriendRequestStatus.PENDING
  };
}

export function channelFriendRowKey(item: ChannelFriendRowItem): string {
  return item.key;
}

export function channelFriendRowRenderKey(item: ChannelFriendRowItem): string {
  return `${item.key}|${item.displayName}|${item.subtitle}|${item.faceUrl}|${item.presenceStatus}|${item.isIntimate ? 1 : 0}|${item.isBlocked ? 1 : 0}|${item.canPullToVoice ? 1 : 0}|${item.requestStatus}`;
}

export function channelFriendRowSameContent(a: ChannelFriendRowItem, b: ChannelFriendRowItem): boolean {
  return (
    a.key === b.key &&
    a.kind === b.kind &&
    a.userId === b.userId &&
    a.displayName === b.displayName &&
    a.subtitle === b.subtitle &&
    a.faceUrl === b.faceUrl &&
    a.presenceStatus === b.presenceStatus &&
    a.isIntimate === b.isIntimate &&
    a.isBlocked === b.isBlocked &&
    a.canPullToVoice === b.canPullToVoice &&
    a.requestId === b.requestId &&
    a.requestGreeting === b.requestGreeting &&
    a.requestStatus === b.requestStatus
  );
}

export enum ChannelTreeRowKind {
  CATEGORY_HEADER = 'category_header',
  TEXT_SECTION_HEADER = 'text_header',
  TEXT_CHANNEL = 'text_channel',
  VOICE_SECTION_HEADER = 'voice_header',
  VOICE_CHANNEL = 'voice_channel',
  VOICE_MEMBER = 'voice_member'
}

export interface FlattenedChannelTreeNode {
  key: string;
  kind: ChannelTreeRowKind;
  guildId: string;
  channelId: string;
  name: string;
  topic: string;
  lastMsgPreview: string;
  unreadCount: number;
  followed: boolean;
  dndMuted: boolean;
  collapsed: boolean;
  selected: boolean;
  connectedHere: boolean;
  canCreateInSection: boolean;
  canManageChannel: boolean;
  liveActive: boolean;
  memberCount: number;
  userLimit: number;
  bitrateKbps: number;
  memberUserId: string;
  memberNickname: string;
  memberAvatarColor: string;
  memberRoleBadge: string;
  memberSelfMuted: boolean;
  memberSelfDeafened: boolean;
  memberServerMuted: boolean;
  memberScreenSharing: boolean;
  memberCameraOn: boolean;
  memberSpeaking: boolean;
}

export function createPlaceholderTreeNode(): FlattenedChannelTreeNode {
  return {
    key: 'placeholder',
    kind: ChannelTreeRowKind.TEXT_CHANNEL,
    guildId: '',
    channelId: '',
    name: '',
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
    liveActive: false,
    memberCount: 0,
    userLimit: 0,
    bitrateKbps: 64,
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

export function copyFlattenedTreeNode(src: FlattenedChannelTreeNode): FlattenedChannelTreeNode {
  return {
    key: src.key,
    kind: src.kind,
    guildId: src.guildId,
    channelId: src.channelId,
    name: src.name,
    topic: src.topic,
    lastMsgPreview: src.lastMsgPreview,
    unreadCount: src.unreadCount,
    followed: src.followed,
    dndMuted: src.dndMuted,
    collapsed: src.collapsed,
    selected: src.selected,
    connectedHere: src.connectedHere,
    canCreateInSection: src.canCreateInSection,
    canManageChannel: src.canManageChannel,
    liveActive: src.liveActive,
    memberCount: src.memberCount,
    userLimit: src.userLimit,
    bitrateKbps: src.bitrateKbps,
    memberUserId: src.memberUserId,
    memberNickname: src.memberNickname,
    memberAvatarColor: src.memberAvatarColor,
    memberRoleBadge: src.memberRoleBadge,
    memberSelfMuted: src.memberSelfMuted,
    memberSelfDeafened: src.memberSelfDeafened,
    memberServerMuted: src.memberServerMuted,
    memberScreenSharing: src.memberScreenSharing,
    memberCameraOn: src.memberCameraOn,
    memberSpeaking: src.memberSpeaking
  };
}

export function channelTreeNodeKey(node: FlattenedChannelTreeNode): string {
  return node.key;
}

export function channelTreeNodeRenderKey(node: FlattenedChannelTreeNode): string {
  return `${node.key}|${node.name}|${node.topic}|${node.lastMsgPreview}|${node.unreadCount}|${node.followed ? 1 : 0}|${node.dndMuted ? 1 : 0}|${node.collapsed ? 1 : 0}|${node.selected ? 1 : 0}|${node.connectedHere ? 1 : 0}|${node.canCreateInSection ? 1 : 0}|${node.canManageChannel ? 1 : 0}|${node.liveActive ? 1 : 0}|${node.memberCount}|${node.userLimit}|${node.memberNickname}|${node.memberRoleBadge}|${node.memberSelfMuted ? 1 : 0}|${node.memberSelfDeafened ? 1 : 0}|${node.memberServerMuted ? 1 : 0}|${node.memberScreenSharing ? 1 : 0}|${node.memberCameraOn ? 1 : 0}|${node.memberSpeaking ? 1 : 0}`;
}

export function channelTreeNodeSameContent(a: FlattenedChannelTreeNode, b: FlattenedChannelTreeNode): boolean {
  return (
    a.key === b.key &&
    a.kind === b.kind &&
    a.channelId === b.channelId &&
    a.name === b.name &&
    a.topic === b.topic &&
    a.lastMsgPreview === b.lastMsgPreview &&
    a.unreadCount === b.unreadCount &&
    a.followed === b.followed &&
    a.dndMuted === b.dndMuted &&
    a.collapsed === b.collapsed &&
    a.selected === b.selected &&
    a.connectedHere === b.connectedHere &&
    a.canCreateInSection === b.canCreateInSection &&
    a.canManageChannel === b.canManageChannel &&
    a.liveActive === b.liveActive &&
    a.memberCount === b.memberCount &&
    a.userLimit === b.userLimit &&
    a.memberNickname === b.memberNickname &&
    a.memberRoleBadge === b.memberRoleBadge &&
    a.memberSelfMuted === b.memberSelfMuted &&
    a.memberSelfDeafened === b.memberSelfDeafened &&
    a.memberServerMuted === b.memberServerMuted &&
    a.memberScreenSharing === b.memberScreenSharing &&
    a.memberCameraOn === b.memberCameraOn &&
    a.memberSpeaking === b.memberSpeaking
  );
}

export enum ChannelMessageRowKind {
  DATE_DIVIDER = 'date_divider',
  MESSAGE = 'message'
}

export interface ChannelMessageRowItem {
  key: string;
  rowKind: ChannelMessageRowKind;
  dateLabel: string;
  messageId: string;
  guildId: string;
  channelId: string;
  seq: number;
  viewerUserId: string;
  senderUserId: string;
  senderNickname: string;
  senderRoleColor: string;
  senderAvatarUrl: string;
  isOwnMessage: boolean;
  canManageMessage: boolean;
  msgKind: string;
  content: string;
  imageUrl: string;
  imageWidth: number;
  imageHeight: number;
  inviteGuildId: string;
  inviteChannelId: string;
  inviteChannelName: string;
  isConnectedInviteChannel: boolean;
  replyToId: string;
  replySenderName: string;
  replyPreview: string;
  reactions: Array<MessageReaction>;
  reactionsSig: string;
  pinned: boolean;
  deleted: boolean;
  timeText: string;
}

export function createPlaceholderMessageRow(): ChannelMessageRowItem {
  return {
    key: 'placeholder',
    rowKind: ChannelMessageRowKind.DATE_DIVIDER,
    dateLabel: '',
    messageId: '',
    guildId: '',
    channelId: '',
    seq: 0,
    viewerUserId: '',
    senderUserId: '',
    senderNickname: '',
    senderRoleColor: '',
    senderAvatarUrl: '',
    isOwnMessage: false,
    canManageMessage: false,
    msgKind: 'text',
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
  };
}

export function channelMessageRowKey(item: ChannelMessageRowItem): string {
  return item.key;
}

export function channelMessageRowRenderKey(item: ChannelMessageRowItem): string {
  return `${item.key}|${item.dateLabel}|${item.senderNickname}|${item.senderRoleColor}|${item.senderAvatarUrl}|${item.msgKind}|${item.content}|${item.imageUrl}|${item.imageWidth}x${item.imageHeight}|${item.inviteChannelName}|${item.replySenderName}|${item.replyPreview}|${item.pinned ? 1 : 0}|${item.deleted ? 1 : 0}|${item.reactionsSig}|${item.isConnectedInviteChannel ? 1 : 0}|${item.canManageMessage ? 1 : 0}`;
}

export function channelMessageRowSameContent(a: ChannelMessageRowItem, b: ChannelMessageRowItem): boolean {
  return (
    a.key === b.key &&
    a.rowKind === b.rowKind &&
    a.viewerUserId === b.viewerUserId &&
    a.dateLabel === b.dateLabel &&
    a.senderNickname === b.senderNickname &&
    a.senderRoleColor === b.senderRoleColor &&
    a.senderAvatarUrl === b.senderAvatarUrl &&
    a.msgKind === b.msgKind &&
    a.content === b.content &&
    a.imageUrl === b.imageUrl &&
    a.imageWidth === b.imageWidth &&
    a.imageHeight === b.imageHeight &&
    a.inviteChannelName === b.inviteChannelName &&
    a.replySenderName === b.replySenderName &&
    a.replyPreview === b.replyPreview &&
    a.pinned === b.pinned &&
    a.deleted === b.deleted &&
    a.reactionsSig === b.reactionsSig &&
    a.isConnectedInviteChannel === b.isConnectedInviteChannel &&
    a.canManageMessage === b.canManageMessage
  );
}

export enum GuildRosterRowKind {
  GROUP_HEADER = 'group_header',
  MEMBER = 'member'
}

export interface GuildMemberRosterRowItem {
  key: string;
  kind: GuildRosterRowKind;
  groupTitle: string;
  userId: string;
  nickname: string;
  signature: string;
  avatarColor: string;
  avatarUrl: string;
  roleBadge: string;
  roleColor: string;
  isOwner: boolean;
  online: boolean;
  presenceStatus: UserPresenceStatus;
  activeChannelId: string;
  activeChannelName: string;
  screenSharing: boolean;
  selfMuted: boolean;
  selfDeafened: boolean;
  locallyMuted: boolean;
  localVolumePct: number;
}

export function createPlaceholderRosterRow(): GuildMemberRosterRowItem {
  return {
    key: 'placeholder',
    kind: GuildRosterRowKind.GROUP_HEADER,
    groupTitle: '',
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
  };
}

export function guildRosterRowKey(item: GuildMemberRosterRowItem): string {
  return item.key;
}

export function guildRosterRowRenderKey(item: GuildMemberRosterRowItem): string {
  return `${item.key}|${item.groupTitle}|${item.nickname}|${item.signature}|${item.avatarUrl}|${item.roleBadge}|${item.roleColor}|${item.isOwner ? 1 : 0}|${item.online ? 1 : 0}|${item.presenceStatus}|${item.activeChannelId}|${item.activeChannelName}|${item.screenSharing ? 1 : 0}|${item.selfMuted ? 1 : 0}|${item.selfDeafened ? 1 : 0}|${item.locallyMuted ? 1 : 0}|${item.localVolumePct}`;
}

export function guildRosterRowSameContent(a: GuildMemberRosterRowItem, b: GuildMemberRosterRowItem): boolean {
  return (
    a.key === b.key &&
    a.kind === b.kind &&
    a.groupTitle === b.groupTitle &&
    a.nickname === b.nickname &&
    a.signature === b.signature &&
    a.avatarUrl === b.avatarUrl &&
    a.roleBadge === b.roleBadge &&
    a.roleColor === b.roleColor &&
    a.isOwner === b.isOwner &&
    a.online === b.online &&
    a.presenceStatus === b.presenceStatus &&
    a.activeChannelId === b.activeChannelId &&
    a.activeChannelName === b.activeChannelName &&
    a.screenSharing === b.screenSharing &&
    a.selfMuted === b.selfMuted &&
    a.selfDeafened === b.selfDeafened &&
    a.locallyMuted === b.locallyMuted &&
    a.localVolumePct === b.localVolumePct
  );
}

export interface VoiceStageMemberCardItem {
  userId: string;
  nickname: string;
  avatarColor: string;
  roleBadge: string;
  isLocal: boolean;
  speaking: boolean;
  selfMuted: boolean;
  selfDeafened: boolean;
  serverMuted: boolean;
  screenSharing: boolean;
  cameraOn: boolean;
  locallyMuted: boolean;
  localVolumePct: number;
  selectedForStage: boolean;
}

export function createPlaceholderStageMemberCard(): VoiceStageMemberCardItem {
  return {
    userId: '',
    nickname: '',
    avatarColor: '',
    roleBadge: '',
    isLocal: false,
    speaking: false,
    selfMuted: false,
    selfDeafened: false,
    serverMuted: false,
    screenSharing: false,
    cameraOn: false,
    locallyMuted: false,
    localVolumePct: 100,
    selectedForStage: false
  };
}

export function stageMemberCardKey(item: VoiceStageMemberCardItem): string {
  return item.userId;
}

export function stageMemberCardRenderKey(item: VoiceStageMemberCardItem): string {
  return `${item.userId}|${item.nickname}|${item.roleBadge}|${item.isLocal ? 1 : 0}|${item.speaking ? 1 : 0}|${item.selfMuted ? 1 : 0}|${item.selfDeafened ? 1 : 0}|${item.serverMuted ? 1 : 0}|${item.screenSharing ? 1 : 0}|${item.cameraOn ? 1 : 0}|${item.locallyMuted ? 1 : 0}|${item.localVolumePct}|${item.selectedForStage ? 1 : 0}`;
}

export function stageMemberCardSameContent(a: VoiceStageMemberCardItem, b: VoiceStageMemberCardItem): boolean {
  return (
    a.userId === b.userId &&
    a.nickname === b.nickname &&
    a.roleBadge === b.roleBadge &&
    a.isLocal === b.isLocal &&
    a.speaking === b.speaking &&
    a.selfMuted === b.selfMuted &&
    a.selfDeafened === b.selfDeafened &&
    a.serverMuted === b.serverMuted &&
    a.screenSharing === b.screenSharing &&
    a.cameraOn === b.cameraOn &&
    a.locallyMuted === b.locallyMuted &&
    a.localVolumePct === b.localVolumePct &&
    a.selectedForStage === b.selectedForStage
  );
}

export interface TemplateCardRowItem {
  key: string;
  name: string;
  description: string;
  iconText: string;
  iconColor: string;
  selected: boolean;
}

export function createPlaceholderTemplateCard(): TemplateCardRowItem {
  return {
    key: 'free',
    name: '',
    description: '',
    iconText: 'SF',
    iconColor: '#6366F1',
    selected: false
  };
}

export function templateCardKey(item: TemplateCardRowItem): string {
  return item.key;
}

export function templateCardRenderKey(item: TemplateCardRowItem): string {
  return `${item.key}|${item.name}|${item.description}|${item.iconText}|${item.iconColor}|${item.selected ? 1 : 0}`;
}

export function templateCardSameContent(a: TemplateCardRowItem, b: TemplateCardRowItem): boolean {
  return (
    a.key === b.key &&
    a.name === b.name &&
    a.description === b.description &&
    a.iconText === b.iconText &&
    a.iconColor === b.iconColor &&
    a.selected === b.selected
  );
}

export enum TemplatePreviewRowKind {
  SECTION_HEADER = 'section_header',
  CHANNEL_ITEM = 'channel_item',
  ROLE_ITEM = 'role_item'
}

export interface TemplatePreviewRowItem {
  key: string;
  kind: TemplatePreviewRowKind;
  title: string;
  subtitle: string;
  badgeText: string;
  accentColorHex: string;
  isVoice: boolean;
}

export function createPlaceholderTemplatePreviewRow(): TemplatePreviewRowItem {
  return {
    key: 'placeholder',
    kind: TemplatePreviewRowKind.SECTION_HEADER,
    title: '',
    subtitle: '',
    badgeText: '',
    accentColorHex: '',
    isVoice: false
  };
}

export function templatePreviewRowKey(item: TemplatePreviewRowItem): string {
  return item.key;
}

export function templatePreviewRowRenderKey(item: TemplatePreviewRowItem): string {
  return `${item.key}|${item.kind}|${item.title}|${item.subtitle}|${item.badgeText}|${item.accentColorHex}|${item.isVoice ? 1 : 0}`;
}

export function templatePreviewRowSameContent(a: TemplatePreviewRowItem, b: TemplatePreviewRowItem): boolean {
  return (
    a.key === b.key &&
    a.kind === b.kind &&
    a.title === b.title &&
    a.subtitle === b.subtitle &&
    a.badgeText === b.badgeText &&
    a.accentColorHex === b.accentColorHex &&
    a.isVoice === b.isVoice
  );
}

export interface RoleOptionRowItem {
  roleId: string;
  roleKey: string;
  name: string;
  colorHex: string;
  checked: boolean;
  editable: boolean;
}

export function createPlaceholderRoleOptionRow(): RoleOptionRowItem {
  return {
    roleId: '',
    roleKey: '',
    name: '',
    colorHex: '#10B981',
    checked: false,
    editable: true
  };
}

export function roleOptionRowKey(item: RoleOptionRowItem): string {
  return item.roleId;
}

export function roleOptionRowRenderKey(item: RoleOptionRowItem): string {
  return `${item.roleId}|${item.name}|${item.colorHex}|${item.checked ? 1 : 0}|${item.editable ? 1 : 0}`;
}

export function roleOptionRowSameContent(a: RoleOptionRowItem, b: RoleOptionRowItem): boolean {
  return (
    a.roleId === b.roleId &&
    a.name === b.name &&
    a.colorHex === b.colorHex &&
    a.checked === b.checked &&
    a.editable === b.editable
  );
}

export enum QuickSwitcherTargetKind {
  FRIENDS_HOME = 'friends_home',
  GUILD = 'guild',
  TEXT_CHANNEL = 'text_channel',
  VOICE_CHANNEL = 'voice_channel',
  DM_THREAD = 'dm_thread'
}

export interface QuickSwitcherRowItem {
  key: string;
  targetKind: QuickSwitcherTargetKind;
  guildId: string;
  channelId: string;
  threadId: string;
  peerUserId: string;
  title: string;
  subtitle: string;
  badgeText: string;
}

export function createPlaceholderQuickSwitcherRow(): QuickSwitcherRowItem {
  return {
    key: 'placeholder',
    targetKind: QuickSwitcherTargetKind.FRIENDS_HOME,
    guildId: '',
    channelId: '',
    threadId: '',
    peerUserId: '',
    title: '',
    subtitle: '',
    badgeText: ''
  };
}

export function quickSwitcherRowKey(item: QuickSwitcherRowItem): string {
  return item.key;
}

export function quickSwitcherRowRenderKey(item: QuickSwitcherRowItem): string {
  return `${item.key}|${item.targetKind}|${item.title}|${item.subtitle}|${item.badgeText}`;
}

export function quickSwitcherRowSameContent(a: QuickSwitcherRowItem, b: QuickSwitcherRowItem): boolean {
  return (
    a.key === b.key &&
    a.targetKind === b.targetKind &&
    a.title === b.title &&
    a.subtitle === b.subtitle &&
    a.badgeText === b.badgeText
  );
}

export interface ChannelHostBridgeCallbacks {
  onOpenSettings: () => void;
  onStartDirectCall: (targetUserId: string, targetName: string, callType: CallType) => void;
  hasActiveDirectCall: () => boolean;
  onSendFriendRequest: (targetAccountOrId: string, greeting: string) => Promise<boolean>;
  onRespondFriendRequest: (requestId: string, accept: boolean) => void;
  onRefreshContacts: () => void;
  onToggleIntimateContact: (targetUserId: string, intimate: boolean) => Promise<boolean>;
  onToggleBlockedContact: (targetUserId: string, blocked: boolean) => Promise<boolean>;
  onSyncContinuousVoiceTask: (
    active: boolean,
    title: string,
    subtitle: string,
    hasVideoOrShare: boolean,
    micMuted: boolean
  ) => void;
  onShowToast: (message: string) => void;
}

export function createDefaultChannelHostCallbacks(): ChannelHostBridgeCallbacks {
  return {
    onOpenSettings: () => {},
    onStartDirectCall: (_u: string, _n: string, _t: CallType) => {},
    hasActiveDirectCall: (): boolean => false,
    onSendFriendRequest: async (_t: string, _g: string): Promise<boolean> => false,
    onRespondFriendRequest: (_r: string, _a: boolean) => {},
    onRefreshContacts: () => {},
    onToggleIntimateContact: async (_u: string, _i: boolean): Promise<boolean> => false,
    onToggleBlockedContact: async (_u: string, _b: boolean): Promise<boolean> => false,
    onSyncContinuousVoiceTask: (_a: boolean, _t: string, _s: string, _v: boolean, _m: boolean) => {},
    onShowToast: (_m: string) => {}
  };
}

export function isReactionActiveForUser(r: MessageReaction, selfUserId: string): boolean {
  return r.me || (selfUserId.length > 0 && r.userIds.indexOf(selfUserId) >= 0);
}

export function normalizeReactionsForUser(
  reactions: Array<MessageReaction>,
  selfUserId: string
): Array<MessageReaction> {
  const out: Array<MessageReaction> = [];
  for (let i: number = 0; i < reactions.length; i++) {
    const copy: MessageReaction = copyMessageReaction(reactions[i]);
    copy.me = isReactionActiveForUser(copy, selfUserId);
    out.push(copy);
  }
  return out;
}

export function buildReactionsSignature(reactions: Array<MessageReaction>): string {
  if (reactions.length === 0) {
    return '';
  }
  const parts: Array<string> = [];
  for (let i: number = 0; i < reactions.length; i++) {
    const r: MessageReaction = reactions[i];
    parts.push(`${r.emoji}:${r.count}:${r.me ? 1 : 0}`);
  }
  return parts.join('|');
}

export function cloneReactionArray(reactions: Array<MessageReaction>): Array<MessageReaction> {
  const out: Array<MessageReaction> = [];
  for (let i: number = 0; i < reactions.length; i++) {
    out.push(copyMessageReaction(reactions[i]));
  }
  return out;
}

export function formatPad2(val: number): string {
  const safe: number = Math.max(0, Math.trunc(val));
  return safe < 10 ? `0${safe}` : `${safe}`;
}

export function formatClockHhMm(epochMs: number): string {
  if (epochMs <= 0) {
    return '';
  }
  const d: Date = new Date(epochMs);
  return `${formatPad2(d.getHours())}:${formatPad2(d.getMinutes())}`;
}

export function formatDateYmd(epochMs: number): string {
  if (epochMs <= 0) {
    return '';
  }
  const d: Date = new Date(epochMs);
  return `${d.getFullYear()}-${formatPad2(d.getMonth() + 1)}-${formatPad2(d.getDate())}`;
}
