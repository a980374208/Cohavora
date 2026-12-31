// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export const GUILD_PERM_VIEW: number = 1;
export const GUILD_PERM_SEND_MSG: number = 2;
export const GUILD_PERM_MANAGE_MSG: number = 4;
export const GUILD_PERM_MANAGE_TEXT_CH: number = 8;
export const GUILD_PERM_CONNECT_VOICE: number = 16;
export const GUILD_PERM_SPEAK_VOICE: number = 32;
export const GUILD_PERM_SHARE_SCREEN: number = 64;
export const GUILD_PERM_KICK_VOICE: number = 128;
export const GUILD_PERM_MANAGE_VOICE_CH: number = 256;
export const GUILD_PERM_CREATE_INVITE: number = 512;
export const GUILD_PERM_MANAGE_ROLES: number = 1024;
export const GUILD_PERM_ADMIN: number = 2048;

export const DND_DURATION_OFF_MINUTES: number = 0;
export const DND_DURATION_15_MINUTES: number = 15;
export const DND_DURATION_1_HOUR_MINUTES: number = 60;
export const DND_DURATION_8_HOURS_MINUTES: number = 480;
export const DND_DURATION_24_HOURS_MINUTES: number = 1440;
export const DND_DURATION_UNTIL_TURNED_OFF: number = -1;

export function hasGuildPermission(myPermissions: number, isOwner: boolean, permBit: number): boolean {
  if (isOwner) {
    return true;
  }
  const mask: number = Math.trunc(myPermissions);
  if ((mask & GUILD_PERM_ADMIN) !== 0) {
    return true;
  }
  return (mask & permBit) !== 0;
}

export interface GuildRole {
  roleId: string;
  guildId: string;
  key: string;
  name: string;
  description?: string;
  colorHex: string;
  permissions: number;
  position: number;
  hoist?: boolean;
  mentionable?: boolean;
  isSystem: boolean;
}

export interface GuildChannel {
  channelId: string;
  guildId: string;
  parentId: string;
  kind: string;
  name: string;
  topic: string;
  position: number;
  userLimit: number;
  bitrateKbps: number;
  locked?: boolean;
  exposeVoicePresence?: boolean;
  lastMsgSeq: number;
  lastMsgPreview: string;
  lastMsgAtMs: number;
  unreadCount: number;
  muteUntilMs: number;
  followed: boolean;
  collapsed: boolean;
  lastReadSeq: number;
}

export interface VoiceMemberState {
  guildId: string;
  channelId: string;
  userId: string;
  nickname: string;
  avatarColor: string;
  roleBadge: string;
  selfMuted: boolean;
  selfDeafened: boolean;
  serverMuted: boolean;
  screenSharing: boolean;
  shareTitle: string;
  cameraOn: boolean;
  joinedAtMs: number;
}

export interface GuildSnapshot {
  guildId: string;
  name: string;
  iconText: string;
  iconColor: string;
  iconUrl?: string;
  description?: string;
  inviteOnly?: boolean;
  ownerUserId: string;
  templateKey: string;
  regionTag: string;
  inviteCode: string;
  muteUntilMs: number;
  allowDirectMessages: boolean;
  suppressEveryone: boolean;
  unreadCount: number;
  roles: Array<GuildRole>;
  myRoleIds: Array<string>;
  myPermissions: number;
  channels: Array<GuildChannel>;
  voiceStates: Array<VoiceMemberState>;
}

export interface GuildBan {
  guildId: string;
  userId: string;
  account: string;
  nickname: string;
  avatarUrl?: string;
  operatorUserId: string;
  operatorNickname: string;
  reason: string;
  createdAtMs: number;
}

export interface UploadedMediaInfo {
  mediaId: string;
  url: string;
  mimeType: string;
  sizeBytes: number;
  width: number;
  height: number;
}

export interface UpsertGuildRoleResult {
  role: GuildRole;
  roles: Array<GuildRole>;
}

export interface DeleteGuildRoleResult {
  guildId: string;
  roleId: string;
  roles: Array<GuildRole>;
}

export interface UpdateGuildPatch {
  guildId: string;
  name?: string;
  iconText?: string;
  iconColor?: string;
  iconUrl?: string;
  description?: string;
  regionTag?: string;
  inviteOnly?: boolean;
}

export interface UpsertGuildRoleInput {
  guildId: string;
  roleId?: string;
  name: string;
  description?: string;
  colorHex?: string;
  permissions: number;
  hoist?: boolean;
  mentionable?: boolean;
}

export interface GuildMember {
  guildId: string;
  userId: string;
  nickname: string;
  signature: string;
  avatarColor: string;
  avatarUrl?: string;
  roleIds: Array<string>;
  roleBadge: string;
  roleColor: string;
  isOwner: boolean;
  online: boolean;
  presenceStatus: string;
  activeChannelId: string;
  activeChannelName: string;
  screenSharing: boolean;
  selfMuted: boolean;
  selfDeafened: boolean;
  joinedAtMs: number;
}

export interface MessageReaction {
  emoji: string;
  count: number;
  userIds: Array<string>;
  me: boolean;
}

export interface ChannelMessage {
  messageId: string;
  guildId: string;
  channelId: string;
  seq: number;
  senderUserId: string;
  senderNickname: string;
  senderRoleColor: string;
  senderAvatarUrl?: string;
  kind: string;
  content: string;
  imageUrl?: string;
  imageWidth?: number;
  imageHeight?: number;
  inviteChannelId: string;
  inviteChannelName: string;
  replyToId: string;
  replySenderName: string;
  replyPreview: string;
  mentions: Array<string>;
  reactions: Array<MessageReaction>;
  pinned: boolean;
  createdAtMs: number;
  deleted: boolean;
}

export interface ChannelMessagePage {
  guildId: string;
  channelId: string;
  messages: Array<ChannelMessage>;
  hasMore: boolean;
}

export interface JoinVoiceCredentials {
  guildId: string;
  channelId: string;
  roomName: string;
  livekitUrl: string;
  token: string;
  voiceStates: Array<VoiceMemberState>;
}

export interface CreateGuildInviteResult {
  guildId: string;
  channelId: string;
  inviteCode: string;
}

export interface SetGuildPrefPatch {
  guildId: string;
  channelId?: string;
  muteDurationMinutes?: number;
  followed?: boolean;
  collapsed?: boolean;
  markReadSeq?: number;
  allowDirectMessages?: boolean;
  suppressEveryone?: boolean;
}

export interface SetGuildPrefResult {
  guildId: string;
  channelId: string;
  muteUntilMs: number;
  followed: boolean;
  collapsed: boolean;
  lastReadSeq: number;
  allowDirectMessages: boolean;
  suppressEveryone: boolean;
}

export interface DmThread {
  threadId: string;
  peerUserId: string;
  peerNickname: string;
  peerSignature: string;
  isSystem: boolean;
  systemBadge: string;
  online: boolean;
  lastSeq: number;
  lastPreview: string;
  lastMsgAtMs: number;
  lastReadSeq: number;
  unreadCount: number;
}

export interface DmMessage {
  messageId: string;
  threadId: string;
  seq: number;
  senderUserId: string;
  senderNickname: string;
  senderAvatarUrl?: string;
  kind: string;
  content: string;
  imageUrl?: string;
  imageWidth?: number;
  imageHeight?: number;
  inviteGuildId: string;
  inviteChannelId: string;
  inviteChannelName: string;
  replyToId: string;
  replyPreview: string;
  reactions: Array<MessageReaction>;
  createdAtMs: number;
}

export interface DmMessagePage {
  threadId: string;
  messages: Array<DmMessage>;
  hasMore: boolean;
}

export interface DmSendResult {
  thread: DmThread;
  message: DmMessage;
}

export interface GuildTemplateChannelPreview {
  kind: string;
  category: string;
  name: string;
  topic: string;
  userLimit: number;
  bitrateKbps: number;
}

export interface GuildManagementRoleSpec {
  key: string;
  name: string;
  colorHex: string;
  permissions: number;
  description: string;
}

export interface GuildTemplateItem {
  key: string;
  name: string;
  description: string;
  iconText: string;
  iconColor: string;
  textChannels: Array<GuildTemplateChannelPreview>;
  voiceChannels: Array<GuildTemplateChannelPreview>;
  channels: Array<GuildTemplateChannelPreview>;
  managementRoles: Array<GuildManagementRoleSpec>;
}

export interface GuildTemplatesCatalog {
  lang: string;
  managementRoles: Array<GuildManagementRoleSpec>;
  templates: Array<GuildTemplateItem>;
}

export interface VoiceStateUpdatedWsEvent {
  voiceState: VoiceMemberState;
  left: boolean;
}

export interface ChannelMessageDeletedWsEvent {
  guildId: string;
  channelId: string;
  messageId: string;
  seq?: number;
}

export interface GuildStructureUpdatedWsEvent {
  guildId: string;
  action: string;
  channelId: string;
  channel: GuildChannel | null;
}

export interface GuildMemberRoleUpdatedWsEvent {
  guildId: string;
  targetUserId: string;
  roleIds: Array<string>;
  permissions: number;
}

export interface ParticipantLocalAudioPref {
  userId: string;
  volumePercent: number;
  locallyMuted: boolean;
}

export interface ParticipantAudioPrefsStore {
  loadParticipantAudioPrefs(serverUrl: string, userId: string): Array<ParticipantLocalAudioPref>;
  saveParticipantAudioPrefs(
    serverUrl: string,
    userId: string,
    entries: Array<ParticipantLocalAudioPref>
  ): void;
}

export function copyStringList(src: Array<string>): Array<string> {
  const out: Array<string> = [];
  for (let i: number = 0; i < src.length; i++) {
    out.push(src[i]);
  }
  return out;
}

export function copyGuildRole(src: GuildRole): GuildRole {
  return {
    roleId: src.roleId,
    guildId: src.guildId,
    key: src.key,
    name: src.name,
    description: src.description ?? '',
    colorHex: src.colorHex,
    permissions: src.permissions,
    position: src.position,
    hoist: src.hoist ?? false,
    mentionable: src.mentionable ?? false,
    isSystem: src.isSystem
  };
}

export function copyGuildChannel(src: GuildChannel): GuildChannel {
  return {
    channelId: src.channelId,
    guildId: src.guildId,
    parentId: src.parentId,
    kind: src.kind,
    name: src.name,
    topic: src.topic,
    position: src.position,
    userLimit: src.userLimit,
    bitrateKbps: src.bitrateKbps,
    locked: src.locked ?? false,
    exposeVoicePresence: src.exposeVoicePresence ?? false,
    lastMsgSeq: src.lastMsgSeq,
    lastMsgPreview: src.lastMsgPreview,
    lastMsgAtMs: src.lastMsgAtMs,
    unreadCount: src.unreadCount,
    muteUntilMs: src.muteUntilMs,
    followed: src.followed,
    collapsed: src.collapsed,
    lastReadSeq: src.lastReadSeq
  };
}

export function copyVoiceMemberState(src: VoiceMemberState): VoiceMemberState {
  return {
    guildId: src.guildId,
    channelId: src.channelId,
    userId: src.userId,
    nickname: src.nickname,
    avatarColor: src.avatarColor,
    roleBadge: src.roleBadge,
    selfMuted: src.selfMuted,
    selfDeafened: src.selfDeafened,
    serverMuted: src.serverMuted,
    screenSharing: src.screenSharing,
    shareTitle: src.shareTitle,
    cameraOn: src.cameraOn,
    joinedAtMs: src.joinedAtMs
  };
}

export function copyGuildSnapshot(src: GuildSnapshot): GuildSnapshot {
  const rolesCopy: Array<GuildRole> = [];
  for (let i: number = 0; i < src.roles.length; i++) {
    rolesCopy.push(copyGuildRole(src.roles[i]));
  }
  const channelsCopy: Array<GuildChannel> = [];
  for (let i: number = 0; i < src.channels.length; i++) {
    channelsCopy.push(copyGuildChannel(src.channels[i]));
  }
  const voiceCopy: Array<VoiceMemberState> = [];
  for (let i: number = 0; i < src.voiceStates.length; i++) {
    voiceCopy.push(copyVoiceMemberState(src.voiceStates[i]));
  }
  return {
    guildId: src.guildId,
    name: src.name,
    iconText: src.iconText,
    iconColor: src.iconColor,
    iconUrl: src.iconUrl ?? '',
    description: src.description ?? '',
    inviteOnly: src.inviteOnly ?? false,
    ownerUserId: src.ownerUserId,
    templateKey: src.templateKey,
    regionTag: src.regionTag,
    inviteCode: src.inviteCode,
    muteUntilMs: src.muteUntilMs,
    allowDirectMessages: src.allowDirectMessages,
    suppressEveryone: src.suppressEveryone,
    unreadCount: src.unreadCount,
    roles: rolesCopy,
    myRoleIds: copyStringList(src.myRoleIds),
    myPermissions: src.myPermissions,
    channels: channelsCopy,
    voiceStates: voiceCopy
  };
}

export function copyGuildMember(src: GuildMember): GuildMember {
  return {
    guildId: src.guildId,
    userId: src.userId,
    nickname: src.nickname,
    signature: src.signature,
    avatarColor: src.avatarColor,
    avatarUrl: src.avatarUrl ?? '',
    roleIds: copyStringList(src.roleIds),
    roleBadge: src.roleBadge,
    roleColor: src.roleColor,
    isOwner: src.isOwner,
    online: src.online,
    presenceStatus: src.presenceStatus,
    activeChannelId: src.activeChannelId,
    activeChannelName: src.activeChannelName,
    screenSharing: src.screenSharing,
    selfMuted: src.selfMuted,
    selfDeafened: src.selfDeafened,
    joinedAtMs: src.joinedAtMs
  };
}

export function copyMessageReaction(src: MessageReaction): MessageReaction {
  return {
    emoji: src.emoji,
    count: src.count,
    userIds: copyStringList(src.userIds),
    me: src.me
  };
}

export function copyChannelMessage(src: ChannelMessage): ChannelMessage {
  const reactionsCopy: Array<MessageReaction> = [];
  for (let i: number = 0; i < src.reactions.length; i++) {
    reactionsCopy.push(copyMessageReaction(src.reactions[i]));
  }
  return {
    messageId: src.messageId,
    guildId: src.guildId,
    channelId: src.channelId,
    seq: src.seq,
    senderUserId: src.senderUserId,
    senderNickname: src.senderNickname,
    senderRoleColor: src.senderRoleColor,
    senderAvatarUrl: src.senderAvatarUrl ?? '',
    kind: src.kind,
    content: src.content,
    imageUrl: src.imageUrl ?? '',
    imageWidth: src.imageWidth ?? 0,
    imageHeight: src.imageHeight ?? 0,
    inviteChannelId: src.inviteChannelId,
    inviteChannelName: src.inviteChannelName,
    replyToId: src.replyToId,
    replySenderName: src.replySenderName,
    replyPreview: src.replyPreview,
    mentions: copyStringList(src.mentions),
    reactions: reactionsCopy,
    pinned: src.pinned,
    createdAtMs: src.createdAtMs,
    deleted: src.deleted
  };
}

export function copyDmThread(src: DmThread): DmThread {
  return {
    threadId: src.threadId,
    peerUserId: src.peerUserId,
    peerNickname: src.peerNickname,
    peerSignature: src.peerSignature,
    isSystem: src.isSystem,
    systemBadge: src.systemBadge,
    online: src.online,
    lastSeq: src.lastSeq,
    lastPreview: src.lastPreview,
    lastMsgAtMs: src.lastMsgAtMs,
    lastReadSeq: src.lastReadSeq,
    unreadCount: src.unreadCount
  };
}

export function copyDmMessage(src: DmMessage): DmMessage {
  const reactionsCopy: Array<MessageReaction> = [];
  for (let i: number = 0; i < src.reactions.length; i++) {
    reactionsCopy.push(copyMessageReaction(src.reactions[i]));
  }
  return {
    messageId: src.messageId,
    threadId: src.threadId,
    seq: src.seq,
    senderUserId: src.senderUserId,
    senderNickname: src.senderNickname,
    senderAvatarUrl: src.senderAvatarUrl ?? '',
    kind: src.kind,
    content: src.content,
    imageUrl: src.imageUrl ?? '',
    imageWidth: src.imageWidth ?? 0,
    imageHeight: src.imageHeight ?? 0,
    inviteGuildId: src.inviteGuildId,
    inviteChannelId: src.inviteChannelId,
    inviteChannelName: src.inviteChannelName,
    replyToId: src.replyToId,
    replyPreview: src.replyPreview,
    reactions: reactionsCopy,
    createdAtMs: src.createdAtMs
  };
}

const RELATIVE_MEDIA_PATH_REGEX: RegExp = /^\/media\/m_[A-Za-z0-9_]{1,62}$/;
const DECIMAL_IPV4_REGEX: RegExp = /^(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/;
const NUMERIC_LIKE_HOST_REGEX: RegExp = /^(?:0x[0-9a-f]+|\d+)(?:\.(?:0x[0-9a-f]+|\d+)){0,3}$/;
const PORT_DIGITS_REGEX: RegExp = /^\d{1,5}$/;
const HEX_GROUP_REGEX: RegExp = /^[0-9a-f]{1,4}$/;

let activeMediaServerBaseUrl: string = '';

interface ParsedHttpOrigin {
  scheme: string;
  host: string;
  port: number;
}

function hasControlOrWhitespace(text: string): boolean {
  for (let i: number = 0; i < text.length; i++) {
    const code: number = text.charCodeAt(i);
    if (code <= 0x20 || code === 0x7f) {
      return true;
    }
  }
  return /\s/.test(text);
}

function parseHttpUrlOrigin(raw: string): ParsedHttpOrigin | null {
  if (raw.length === 0 || hasControlOrWhitespace(raw)) {
    return null;
  }
  const lower: string = raw.toLowerCase();
  let scheme: string = '';
  if (lower.startsWith('https://')) {
    scheme = 'https';
  } else if (lower.startsWith('http://')) {
    scheme = 'http';
  } else {
    return null;
  }
  const rest: string = raw.substring(scheme.length + 3);
  let authorityEnd: number = rest.length;
  for (let i: number = 0; i < rest.length; i++) {
    const ch: string = rest.charAt(i);
    if (ch === '/' || ch === '?' || ch === '#') {
      authorityEnd = i;
      break;
    }
  }
  const authority: string = rest.substring(0, authorityEnd);
  if (authority.length === 0 || authority.indexOf('@') >= 0 || authority.indexOf('\\') >= 0) {
    return null;
  }

  const defaultPort: number = scheme === 'https' ? 443 : 80;
  let host: string = '';
  let port: number = defaultPort;

  if (authority.startsWith('[')) {
    const closeIdx: number = authority.indexOf(']');
    if (closeIdx <= 1) {
      return null;
    }
    host = authority.substring(1, closeIdx).toLowerCase();
    const tail: string = authority.substring(closeIdx + 1);
    if (tail.length > 0) {
      if (!tail.startsWith(':')) {
        return null;
      }
      const portStr: string = tail.substring(1);
      if (!PORT_DIGITS_REGEX.test(portStr)) {
        return null;
      }
      const parsedPort: number = Number(portStr);
      if (!Number.isInteger(parsedPort) || parsedPort < 1 || parsedPort > 65535) {
        return null;
      }
      port = parsedPort;
    }
  } else {
    if (authority.indexOf('[') >= 0 || authority.indexOf(']') >= 0) {
      return null;
    }
    const colonIdx: number = authority.indexOf(':');
    if (colonIdx >= 0) {
      if (authority.indexOf(':', colonIdx + 1) >= 0) {
        return null;
      }
      host = authority.substring(0, colonIdx).toLowerCase();
      const portStr: string = authority.substring(colonIdx + 1);
      if (!PORT_DIGITS_REGEX.test(portStr)) {
        return null;
      }
      const parsedPort: number = Number(portStr);
      if (!Number.isInteger(parsedPort) || parsedPort < 1 || parsedPort > 65535) {
        return null;
      }
      port = parsedPort;
    } else {
      host = authority.toLowerCase();
    }
  }

  const normalizedHost: string = host.replace(/\.+$/, '');
  if (normalizedHost.length === 0) {
    return null;
  }
  return {
    scheme: scheme,
    host: normalizedHost,
    port: port
  };
}

function parseStrictIpv4Octets(host: string): Array<number> | null {
  const m: RegExpExecArray | null = DECIMAL_IPV4_REGEX.exec(host);
  if (m === null) {
    return null;
  }
  const octets: Array<number> = [];
  for (let i: number = 1; i <= 4; i++) {
    const part: string = m[i];
    if (part.length > 1 && part.startsWith('0')) {
      return null;
    }
    const val: number = Number(part);
    if (!Number.isInteger(val) || val < 0 || val > 255) {
      return null;
    }
    octets.push(val);
  }
  return octets;
}

function isPrivateOrBlockedIpv4(octets: Array<number>): boolean {
  const a: number = octets[0];
  const b: number = octets[1];
  if (a === 0 || a === 10 || a === 127 || a >= 224) {
    return true;
  }
  if (a === 100 && (b & 0xc0) === 64) {
    return true;
  }
  if (a === 169 && b === 254) {
    return true;
  }
  if (a === 172 && b >= 16 && b <= 31) {
    return true;
  }
  if (a === 192 && b === 168) {
    return true;
  }
  return false;
}

function parseIpv6Groups(host: string): Array<number> | null {
  let clean: string = host.trim().toLowerCase();
  if (clean.length === 0 || clean.indexOf('%') >= 0 || clean.indexOf(':') < 0) {
    return null;
  }
  let ipv4Tail: Array<number> | null = null;
  const lastColon: number = clean.lastIndexOf(':');
  if (lastColon >= 0 && clean.indexOf('.', lastColon) >= 0) {
    ipv4Tail = parseStrictIpv4Octets(clean.substring(lastColon + 1));
    if (ipv4Tail === null) {
      return null;
    }
    clean = `${clean.substring(0, lastColon)}:0:0`;
  }
  const halves: Array<string> = clean.split('::');
  if (halves.length > 2) {
    return null;
  }
  const parseSide = (segment: string): Array<number> | null => {
    if (segment.length === 0) {
      return [];
    }
    const parts: Array<string> = segment.split(':');
    const groups: Array<number> = [];
    for (let i: number = 0; i < parts.length; i++) {
      if (!HEX_GROUP_REGEX.test(parts[i])) {
        return null;
      }
      groups.push(Number.parseInt(parts[i], 16));
    }
    return groups;
  };
  const left: Array<number> | null = parseSide(halves[0]);
  if (left === null) {
    return null;
  }
  const full: Array<number> = [];
  if (halves.length === 2) {
    const right: Array<number> | null = parseSide(halves[1]);
    if (right === null) {
      return null;
    }
    const missing: number = 8 - (left.length + right.length);
    if (missing < 1) {
      return null;
    }
    for (let i: number = 0; i < left.length; i++) {
      full.push(left[i]);
    }
    for (let i: number = 0; i < missing; i++) {
      full.push(0);
    }
    for (let i: number = 0; i < right.length; i++) {
      full.push(right[i]);
    }
  } else {
    if (left.length !== 8) {
      return null;
    }
    for (let i: number = 0; i < left.length; i++) {
      full.push(left[i]);
    }
  }
  if (full.length !== 8) {
    return null;
  }
  if (ipv4Tail !== null) {
    full[6] = ((ipv4Tail[0] << 8) | ipv4Tail[1]) & 0xffff;
    full[7] = ((ipv4Tail[2] << 8) | ipv4Tail[3]) & 0xffff;
  }
  return full;
}

function isPrivateOrBlockedHost(host: string): boolean {
  const blockedSuffixes: Array<string> = [
    '.localhost',
    '.local',
    '.internal',
    '.corp',
    '.home.arpa',
    '.lan',
    '.nip.io',
    '.sslip.io',
    '.xip.io'
  ];
  if (host === 'localhost') {
    return true;
  }
  for (let i: number = 0; i < blockedSuffixes.length; i++) {
    const suf: string = blockedSuffixes[i];
    if (host === suf.substring(1) || host.endsWith(suf)) {
      return true;
    }
  }
  if (host.indexOf(':') >= 0) {
    if (
      host === '::1' ||
      host === '::' ||
      host.startsWith('fe80:') ||
      host.startsWith('fc') ||
      host.startsWith('fd') ||
      host.startsWith('::ffff:')
    ) {
      return true;
    }
    const groups: Array<number> | null = parseIpv6Groups(host);
    if (groups === null) {
      return true;
    }
    let allZero: boolean = true;
    for (let i: number = 0; i < 8; i++) {
      if (groups[i] !== 0) {
        allZero = false;
        break;
      }
    }
    if (allZero) {
      return true;
    }
    let prefixZero7: boolean = true;
    for (let i: number = 0; i < 7; i++) {
      if (groups[i] !== 0) {
        prefixZero7 = false;
        break;
      }
    }
    if (prefixZero7 && groups[7] === 1) {
      return true;
    }
    if ((groups[0] & 0xfe00) === 0xfc00 || (groups[0] & 0xffc0) === 0xfe80) {
      return true;
    }
    let prefixZero5: boolean = true;
    for (let i: number = 0; i < 5; i++) {
      if (groups[i] !== 0) {
        prefixZero5 = false;
        break;
      }
    }
    if (prefixZero5 && groups[5] === 0xffff) {
      const embeddedMapped: Array<number> = [
        (groups[6] >> 8) & 0xff,
        groups[6] & 0xff,
        (groups[7] >> 8) & 0xff,
        groups[7] & 0xff
      ];
      return isPrivateOrBlockedIpv4(embeddedMapped);
    }
    if (
      groups[0] === 0x0064 &&
      groups[1] === 0xff9b &&
      groups[2] === 0 &&
      groups[3] === 0 &&
      groups[4] === 0 &&
      groups[5] === 0
    ) {
      const embeddedNat64: Array<number> = [
        (groups[6] >> 8) & 0xff,
        groups[6] & 0xff,
        (groups[7] >> 8) & 0xff,
        groups[7] & 0xff
      ];
      if (isPrivateOrBlockedIpv4(embeddedNat64)) {
        return true;
      }
    }
    return false;
  }
  if (NUMERIC_LIKE_HOST_REGEX.test(host)) {
    const octets: Array<number> | null = parseStrictIpv4Octets(host);
    if (octets === null) {
      return true;
    }
    return isPrivateOrBlockedIpv4(octets);
  }
  const dotIdx: number = host.lastIndexOf('.');
  const lastLabel: string = dotIdx >= 0 ? host.substring(dotIdx + 1) : host;
  if (lastLabel.length === 0 || /^[0-9]+$/.test(lastLabel) || /^0x[0-9a-f]+$/.test(lastLabel)) {
    return true;
  }
  return false;
}

export function setActiveMediaServerBaseUrl(url: string): void {
  const trimmed: string = url.trim().replace(/\/+$/, '');
  if (trimmed.length === 0) {
    activeMediaServerBaseUrl = '';
    return;
  }
  if (parseHttpUrlOrigin(trimmed) === null) {
    return;
  }
  activeMediaServerBaseUrl = trimmed;
}

export function getActiveMediaServerBaseUrl(): string {
  return activeMediaServerBaseUrl;
}

export function resolveChannelMediaUrl(rawUrl: string, overrideBaseUrl?: string): string {
  const trimmed: string = rawUrl.trim();
  if (trimmed.length === 0 || hasControlOrWhitespace(trimmed)) {
    return '';
  }

  const effectiveBaseRaw: string =
    overrideBaseUrl !== undefined && overrideBaseUrl.trim().length > 0
      ? overrideBaseUrl.trim()
      : activeMediaServerBaseUrl;
  const cleanBase: string = effectiveBaseRaw.replace(/\/+$/, '');

  if (RELATIVE_MEDIA_PATH_REGEX.test(trimmed)) {
    if (cleanBase.length === 0 || parseHttpUrlOrigin(cleanBase) === null) {
      return '';
    }
    return `${cleanBase}${trimmed}`;
  }

  const parsedTarget: ParsedHttpOrigin | null = parseHttpUrlOrigin(trimmed);
  if (parsedTarget === null) {
    return '';
  }

  if (cleanBase.length > 0) {
    const parsedBase: ParsedHttpOrigin | null = parseHttpUrlOrigin(cleanBase);
    if (
      parsedBase !== null &&
      parsedBase.scheme === parsedTarget.scheme &&
      parsedBase.host === parsedTarget.host &&
      parsedBase.port === parsedTarget.port
    ) {
      return trimmed;
    }
  }

  if (isPrivateOrBlockedHost(parsedTarget.host)) {
    return '';
  }
  return trimmed;
}
