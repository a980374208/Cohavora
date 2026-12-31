// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { abilityAccessCtrl, common } from '@kit.AbilityKit';
import { pasteboard } from '@kit.BasicServicesKit';
import {
  BusinessNativeBridge,
  CohavoraLogger,
  NativeVoiceSelfAudioState
} from 'core_kernel';
import {
  AppStrings,
  AuthSession,
  ChannelMessage,
  ChannelMessagePage,
  ContactDirectorySnapshot,
  ContactPresenceSnapshot,
  ContactUser,
  DeleteGuildRoleResult,
  DmMessage,
  DmThread,
  GUILD_PERM_ADMIN,
  GUILD_PERM_KICK_VOICE,
  GUILD_PERM_MANAGE_MSG,
  GUILD_PERM_MANAGE_ROLES,
  GUILD_PERM_MANAGE_TEXT_CH,
  GUILD_PERM_MANAGE_VOICE_CH,
  GuildBan,
  GuildChannel,
  GuildMember,
  GuildRole,
  GuildSnapshot,
  GuildTemplateItem,
  GuildTemplatesCatalog,
  MeetingUiState,
  MessageReaction,
  ParticipantAudioPrefsStore,
  ParticipantLocalAudioPref,
  QosMetricsSnapshot,
  RecordingPhase,
  SetGuildPrefPatch,
  UpdateGuildPatch,
  UploadedMediaInfo,
  UpsertGuildRoleInput,
  UpsertGuildRoleResult,
  UserPresenceStatus,
  UserProfile,
  VoiceMemberState,
  copyChannelMessage,
  copyDmMessage,
  copyDmThread,
  copyGuildChannel,
  copyGuildMember,
  copyGuildRole,
  copyGuildSnapshot,
  copyStringList,
  copyVoiceMemberState,
  createEmptyQosSnapshot,
  createInitialMeetingUiState,
  hasGuildPermission,
  resolveChannelMediaUrl,
  setActiveMediaServerBaseUrl
} from 'core_model';
import {
  EventStreamConnectionState,
  HttpApiResult,
  JsonFieldReader,
  OpenMeetingHttpClient,
  OpenMeetingJsonParsers,
  UserEventStreamClient,
  UserStreamEvent,
  UserStreamEventKind
} from 'core_network';
import {
  AudioDenoiseModeUi,
  AudioLevelListener,
  AudioRouteEndpoint,
  AudioRouteKind,
  MediaEffectsController,
  MeetingRoomEngine,
  MeetingStateListener,
  QosUpdateListener,
  createDefaultScreenShareOptions
} from 'core_media';
import { ChannelStrings } from './ChannelStrings';
import {
  ChannelDirectoryChanges, ChannelMessageHistory, MessageHistoryEntry, MessageHistoryRequest
} from './ChannelMessageHistory';
import {
  ChannelFriendsLazyModel,
  ChannelMessageLazyModel,
  DmThreadLazyModel,
  FlattenedChannelTreeLazyModel,
  GuildMemberRosterLazyModel,
  GuildRailLazyModel,
  QuickSwitcherLazyModel,
  RoleOptionsLazyModel,
  TemplateCardsLazyModel,
  TemplatePreviewLazyModel,
  VoiceStageMembersLazyModel
} from './ChannelLazyModels';
import {
  ChannelHostBridgeCallbacks,
  ChannelTreeRowKind,
  FriendFilterKind,
  QuickSwitcherRowItem,
  QuickSwitcherTargetKind,
  createDefaultChannelHostCallbacks,
  isReactionActiveForUser,
  normalizeReactionsForUser
} from './ChannelTypes';

const LOG_TAG: string = 'ChannelWorkspaceCtrl';
const MAX_MESSAGES_PER_CONVERSATION: number = 200;
const MAX_INACTIVE_CONVERSATION_CACHES: number = 16;
const MAX_VOICE_ADMISSION_DEPARTURES: number = 512;
const MAX_SET_TIMEOUT_MS: number = 2147483647;

interface MentionCandidate {
  userId: string;
  nickname: string;
  lowerNickname: string;
}

export type ChannelCenterPaneMode = 'friends_list' | 'dm_chat' | 'text_channel' | 'voice_stage';

export interface ReplyDraftTarget {
  messageId: string;
  senderName: string;
  preview: string;
}

export interface ChannelWorkspaceUiSnapshot {
  loading: boolean;
  friendsRailSelected: boolean;
  selectedGuild: GuildSnapshot | null;
  selectedTextChannel: GuildChannel | null;
  centerPaneMode: ChannelCenterPaneMode;
  compactShowSidebar: boolean;
  friendFilter: FriendFilterKind;
  showAddFriendBar: boolean;
  sidebarSearchQuery: string;
  selectedDmThread: DmThread | null;
  activeVoiceGuildId: string;
  activeVoiceGuildName: string;
  activeVoiceChannelId: string;
  activeVoiceChannelName: string;
  voiceConnecting: boolean;
  voiceConnected: boolean;
  voiceRoomHandle: number;
  voiceAudioState: NativeVoiceSelfAudioState;
  pushToTalkMode: boolean;
  pttTransmitting: boolean;
  aiDenoiseActive: boolean;
  statusFloatVisible: boolean;
  linkDetailsOpen: boolean;
  screenSharingLocal: boolean;
  cameraOnLocal: boolean;
  recordingActive: boolean;
  activeAudioRouteLabel: string;
  qosSnapshot: QosMetricsSnapshot;
  lastTextChannelId: string;
  lastTextChannelName: string;
  rosterVisible: boolean;
  voiceSideChatVisible: boolean;
  voiceAllMembersOpen: boolean;
  stageHeroPrimary: VoiceMemberState | null;
  stageHeroSecondary: VoiceMemberState | null;
  hasActiveStageVideoOrShare: boolean;
  stageVideoParticipantId: string;
  stageVideoTrackSid: string;
  stageVideoIsScreenShare: boolean;
  stageVideoIsLocalCamera: boolean;
  stageVideoTitle: string;
  stageMemberCount: number;
  replyDraft: ReplyDraftTarget | null;
  textOverlayMode: 'none' | 'pins' | 'search';
  textSearchKeyword: string;
  textOverlayLoading: boolean;
  dndSheetOpen: boolean;
  dndTargetGuildId: string;
  dndTargetChannelId: string;
  dndTargetTitle: string;
  dndCurrentlyMuted: boolean;
  dndIsChannelTarget: boolean;
  dndChannelFollowed: boolean;
  dndCanEditChannel: boolean;
  memberMenuOpen: boolean;
  memberMenuTarget: GuildMember | null;
  memberMenuVoiceChannelId: string;
  memberMenuVolumePct: number;
  memberMenuLinearGainText: string;
  memberMenuLocallyMuted: boolean;
  memberMenuCanManageRoles: boolean;
  memberMenuCanKickVoice: boolean;
  wizardOpen: boolean;
  wizardTab: 'create' | 'join';
  selectedTemplate: GuildTemplateItem | null;
  wizardBusy: boolean;
  wizardError: string;
  channelEditorOpen: boolean;
  channelEditorIsEdit: boolean;
  channelEditorChannelId: string;
  channelEditorKind: string;
  channelEditorInitialName: string;
  channelEditorInitialTopic: string;
  channelEditorInitialLimit: number;
  channelEditorInitialBitrate: number;
  channelEditorBusy: boolean;
  quickSwitcherOpen: boolean;
}

export class ChannelWorkspaceController {
  public readonly guildRailModel: GuildRailLazyModel = new GuildRailLazyModel();
  public readonly dmThreadsModel: DmThreadLazyModel = new DmThreadLazyModel();
  public readonly friendsModel: ChannelFriendsLazyModel = new ChannelFriendsLazyModel();
  public readonly channelTreeModel: FlattenedChannelTreeLazyModel = new FlattenedChannelTreeLazyModel();
  public readonly textMessagesModel: ChannelMessageLazyModel = new ChannelMessageLazyModel();
  public readonly overlayMessagesModel: ChannelMessageLazyModel = new ChannelMessageLazyModel();
  public readonly dmMessagesModel: ChannelMessageLazyModel = new ChannelMessageLazyModel();
  public readonly voiceSideChatModel: ChannelMessageLazyModel = new ChannelMessageLazyModel();
  public readonly memberRosterModel: GuildMemberRosterLazyModel = new GuildMemberRosterLazyModel();
  public readonly voiceStageMembersModel: VoiceStageMembersLazyModel = new VoiceStageMembersLazyModel();
  public readonly drawerMembersModel: VoiceStageMembersLazyModel = new VoiceStageMembersLazyModel();
  public readonly templateCardsModel: TemplateCardsLazyModel = new TemplateCardsLazyModel();
  public readonly templatePreviewModel: TemplatePreviewLazyModel = new TemplatePreviewLazyModel();
  public readonly roleOptionsModel: RoleOptionsLazyModel = new RoleOptionsLazyModel();
  public readonly quickSwitcherModel: QuickSwitcherLazyModel = new QuickSwitcherLazyModel();

  private readonly httpClient: OpenMeetingHttpClient;
  private readonly eventStream: UserEventStreamClient;
  private readonly meetingEngine: MeetingRoomEngine;
  private readonly audioPrefsStore: ParticipantAudioPrefsStore | null;
  private hostCallbacks: ChannelHostBridgeCallbacks = createDefaultChannelHostCallbacks();
  private uiContextGetter: (() => common.UIAbilityContext | null) | null = null;

  private sessionUserId: string = '';
  private sessionNickname: string = '';
  private activeAudioPrefsServerUrl: string = '';
  private activeAudioPrefsUserId: string = '';
  private readonly participantLocalVolumes: Map<string, number> = new Map<string, number>();
  private readonly participantLocalMutes: Set<string> = new Set<string>();
  private sessionEpoch: number = 0;
  private voiceOperation: number = 0;
  private voiceRoomGeneration: number = 0;
  private directoryRevision: number = 0;
  private pendingDirectory: ChannelDirectoryChanges | null = null;
  private overlayRevision: number = 0;
  private readonly changedOverlayIds: Set<string> = new Set<string>();
  private activeVoiceRoomName: string = '';
  private activeVoiceJoinedAtMs: number = 0;
  private voiceAudioRevision: number = 0;
  private pttPressed: boolean = false;
  private lastVoiceFlags: string = '';
  private voiceStateWrite: Promise<void> = Promise.resolve();
  private voiceWriteRevision: number = 0;
  private pendingVoiceJoinGuildId: string = '';
  private pendingVoiceJoinChannelId: string = '';
  private readonly pendingVoiceLeaves: Map<string, Promise<void>> = new Map<string, Promise<void>>();
  private rollbackIfVoiceJoinFails: boolean = false;
  private pendingVoiceRemovals: Set<number> = new Set<number>();
  private pendingPeerDepartures: Map<string, number> | null = null;
  private dndExpiryTimerId: number = -1;
  private langCode: string = AppStrings.currentLanguageCode();
  private directory: ContactDirectorySnapshot = { friends: [], friendRequests: [], groups: [], syncedAtMs: 0 };
  private presence: ContactPresenceSnapshot = new ContactPresenceSnapshot();

  private guilds: Array<GuildSnapshot> = [];
  private dmThreads: Array<DmThread> = [];
  private readonly membersByGuild: Map<string, Array<GuildMember>> = new Map<string, Array<GuildMember>>();
  private readonly messagesByChannel: Map<string, Array<ChannelMessage>> = new Map<string, Array<ChannelMessage>>();
  private readonly messagesByDmThread: Map<string, Array<DmMessage>> = new Map<string, Array<DmMessage>>();
  private readonly channelHistory: ChannelMessageHistory<ChannelMessage> =
    new ChannelMessageHistory<ChannelMessage>((msg: ChannelMessage): MessageHistoryEntry => {
      return { id: msg.messageId, seq: msg.seq, deleted: msg.deleted };
    });
  private readonly dmHistory: ChannelMessageHistory<DmMessage> =
    new ChannelMessageHistory<DmMessage>((msg: DmMessage): MessageHistoryEntry => {
      return { id: msg.messageId, seq: msg.seq, deleted: false };
    });
  private historyDetached: boolean = false;
  private dmOpenRevision: number = 0;
  private overlayMessages: Array<ChannelMessage> = [];

  private templatesCatalog: GuildTemplatesCatalog = { lang: 'zh', managementRoles: [], templates: [] };
  private selectedTemplateKey: string = 'friends_play';
  private draftMemberRoleIds: Set<string> = new Set<string>();
  private readonly speakingIdentities: Set<string> = new Set<string>();
  private stageSelectedFocusUserId: string = '';
  private lastChannelViewportSig: string = '';
  private latestEngineState: MeetingUiState = createInitialMeetingUiState();

  private snapshot: ChannelWorkspaceUiSnapshot;
  private listeners: Array<(snap: ChannelWorkspaceUiSnapshot) => void> = [];
  private boundSessionToken: string = '';
  private wsBound: boolean = false;
  private engineBound: boolean = false;

  private readonly wsListener = (evt: UserStreamEvent): void => {
    this.handleStreamEvent(evt);
  };

  private readonly engineStateListener: MeetingStateListener = (
    mState: MeetingUiState, _notice?: string, terminal?: boolean
  ): void => {
    this.handleMeetingEngineState(mState, terminal === true);
  };

  private readonly qosListener: QosUpdateListener = (qos: QosMetricsSnapshot): void => {
    if (!this.snapshot.voiceConnected || !this.isMatchingActiveVoiceEngineRoom(this.latestEngineState)) {
      return;
    }
    this.snapshot.qosSnapshot = qos;
    this.emitSnapshot();
  };

  private readonly audioLevelListener: AudioLevelListener = (
    identity: string,
    _level: number,
    isSpeaking: boolean
  ): void => {
    if (!this.snapshot.voiceConnected || !this.isMatchingActiveVoiceEngineRoom(this.latestEngineState)) {
      return;
    }
    const clean: string = identity.trim().length > 0 ? identity.trim() : this.sessionUserId;
    if (clean.length === 0) {
      return;
    }
    const had: boolean = this.speakingIdentities.has(clean);
    if (isSpeaking && !had) {
      this.speakingIdentities.add(clean);
      this.refreshActiveGuildProjections();
      this.emitSnapshot();
    } else if (!isSpeaking && had) {
      this.speakingIdentities.delete(clean);
      this.refreshActiveGuildProjections();
      this.emitSnapshot();
    }
  };

  constructor(
    httpClient: OpenMeetingHttpClient,
    eventStream: UserEventStreamClient,
    meetingEngine: MeetingRoomEngine,
    audioPrefsStore: ParticipantAudioPrefsStore | null = null
  ) {
    this.httpClient = httpClient;
    this.eventStream = eventStream;
    this.meetingEngine = meetingEngine;
    this.audioPrefsStore = audioPrefsStore;
    this.snapshot = this.createInitialSnapshot();
  }

  private createInitialSnapshot(): ChannelWorkspaceUiSnapshot {
    return {
      loading: false,
      friendsRailSelected: true,
      selectedGuild: null,
      selectedTextChannel: null,
      centerPaneMode: 'friends_list',
      compactShowSidebar: true,
      friendFilter: FriendFilterKind.ONLINE,
      showAddFriendBar: false,
      sidebarSearchQuery: '',
      selectedDmThread: null,
      activeVoiceGuildId: '',
      activeVoiceGuildName: '',
      activeVoiceChannelId: '',
      activeVoiceChannelName: '',
      voiceConnecting: false,
      voiceConnected: false,
      voiceRoomHandle: 0,
      voiceAudioState: {
        selfMuted: false,
        selfDeafened: false,
        preDeafenMuted: false
      },
      pushToTalkMode: false,
      pttTransmitting: false,
      aiDenoiseActive: true,
      statusFloatVisible: false,
      linkDetailsOpen: false,
      screenSharingLocal: false,
      cameraOnLocal: false,
      recordingActive: false,
      activeAudioRouteLabel: 'Speaker',
      qosSnapshot: createEmptyQosSnapshot(),
      lastTextChannelId: '',
      lastTextChannelName: '',
      rosterVisible: true,
      voiceSideChatVisible: false,
      voiceAllMembersOpen: false,
      stageHeroPrimary: null,
      stageHeroSecondary: null,
      hasActiveStageVideoOrShare: false,
      stageVideoParticipantId: '',
      stageVideoTrackSid: '',
      stageVideoIsScreenShare: false,
      stageVideoIsLocalCamera: false,
      stageVideoTitle: '',
      stageMemberCount: 0,
      replyDraft: null,
      textOverlayMode: 'none',
      textSearchKeyword: '',
      textOverlayLoading: false,
      dndSheetOpen: false,
      dndTargetGuildId: '',
      dndTargetChannelId: '',
      dndTargetTitle: '',
      dndCurrentlyMuted: false,
      dndIsChannelTarget: false,
      dndChannelFollowed: false,
      dndCanEditChannel: false,
      memberMenuOpen: false,
      memberMenuTarget: null,
      memberMenuVoiceChannelId: '',
      memberMenuVolumePct: 100,
      memberMenuLinearGainText: '1.00',
      memberMenuLocallyMuted: false,
      memberMenuCanManageRoles: false,
      memberMenuCanKickVoice: false,
      wizardOpen: false,
      wizardTab: 'create',
      selectedTemplate: null,
      wizardBusy: false,
      wizardError: '',
      channelEditorOpen: false,
      channelEditorIsEdit: false,
      channelEditorChannelId: '',
      channelEditorKind: 'text',
      channelEditorInitialName: '',
      channelEditorInitialTopic: '',
      channelEditorInitialLimit: 0,
      channelEditorInitialBitrate: 64,
      channelEditorBusy: false,
      quickSwitcherOpen: false
    };
  }

  public getSnapshot(): ChannelWorkspaceUiSnapshot {
    return this.snapshot;
  }

  public setHostBridge(
    callbacks: ChannelHostBridgeCallbacks,
    uiContextGetter: () => common.UIAbilityContext | null
  ): void {
    this.hostCallbacks = callbacks;
    this.uiContextGetter = uiContextGetter;
  }

  public addListener(fn: (snap: ChannelWorkspaceUiSnapshot) => void): void {
    if (this.listeners.indexOf(fn) < 0) {
      this.listeners.push(fn);
    }
    fn(this.snapshot);
  }

  public removeListener(fn: (snap: ChannelWorkspaceUiSnapshot) => void): void {
    const idx: number = this.listeners.indexOf(fn);
    if (idx >= 0) {
      this.listeners.splice(idx, 1);
    }
  }

  public attachRuntimeListeners(): void {
    this.historyDetached = false;
    if (!this.wsBound) {
      this.eventStream.addEventListener(this.wsListener);
      this.wsBound = true;
    }
    if (!this.engineBound) {
      this.meetingEngine.addStateListener(this.engineStateListener);
      this.meetingEngine.addQosListener(this.qosListener);
      this.meetingEngine.addAudioLevelListener(this.audioLevelListener);
      this.meetingEngine.getAudioRouteController().addListener(this.audioRouteListener);
      this.engineBound = true;
    }
  }

  private retireMessageHistory(): void {
    this.directoryRevision++;
    this.pendingDirectory = null;
    this.snapshot.loading = false;
    if (this.snapshot.textOverlayMode !== 'none' || this.overlayMessages.length > 0) {
      this.resetTextOverlay();
    }
    this.channelHistory.clear();
    this.dmHistory.clear();
    this.dmOpenRevision++;
  }

  public detachRuntimeListeners(): void {
    this.historyDetached = true;
    this.retireMessageHistory();
    this.setPttTransmitting(false).catch((err: Object): void => {
      CohavoraLogger.warn(LOG_TAG, 'detachVoiceMic', err);
    });
    this.clearDndExpiryTimer();
    if (this.wsBound) {
      this.eventStream.removeEventListener(this.wsListener);
      this.wsBound = false;
    }
    if (!this.isVoiceActiveOrConnecting()) this.unbindVoiceEngine();
  }

  private unbindVoiceEngine(): void {
    if (this.engineBound) {
      this.meetingEngine.removeStateListener(this.engineStateListener);
      this.meetingEngine.removeQosListener(this.qosListener);
      this.meetingEngine.removeAudioLevelListener(this.audioLevelListener);
      this.meetingEngine.getAudioRouteController().removeListener(this.audioRouteListener);
      this.engineBound = false;
    }
  }

  public isVoiceActiveOrConnecting(): boolean {
    return (
      this.snapshot.voiceConnected ||
      this.snapshot.voiceConnecting ||
      this.pendingVoiceJoinChannelId.length > 0
    );
  }

  private isMatchingActiveVoiceEngineRoom(mState: MeetingUiState): boolean {
    return (
      this.activeVoiceRoomName.length > 0 &&
      mState.meetingId.trim() === this.activeVoiceRoomName &&
      (this.voiceRoomGeneration === 0 || this.voiceRoomGeneration === this.meetingEngine.getRoomGeneration())
    );
  }

  private clearDndExpiryTimer(): void {
    if (this.dndExpiryTimerId !== -1) {
      clearTimeout(this.dndExpiryTimerId);
      this.dndExpiryTimerId = -1;
    }
  }

  private scheduleNextDndExpiryRefresh(): void {
    this.clearDndExpiryTimer();
    if (this.sessionUserId.length === 0 || this.guilds.length === 0) {
      return;
    }
    const nowMs: number = Date.now();
    const earliestExpiryMs: number = FlattenedChannelTreeLazyModel.findEarliestFiniteMuteExpiryMs(
      this.guilds,
      nowMs
    );
    if (earliestExpiryMs <= nowMs) {
      return;
    }
    const delayMs: number = Math.min(
      Math.max(250, earliestExpiryMs - nowMs + 50),
      MAX_SET_TIMEOUT_MS
    );
    const scheduledEpoch: number = this.sessionEpoch;
    this.dndExpiryTimerId = setTimeout((): void => {
      this.dndExpiryTimerId = -1;
      if (scheduledEpoch !== this.sessionEpoch) {
        return;
      }
      if (this.snapshot.dndSheetOpen) {
        const nowTick: number = Date.now();
        if (this.snapshot.dndIsChannelTarget) {
          const ch: GuildChannel | null = this.findChannel(
            this.snapshot.dndTargetGuildId,
            this.snapshot.dndTargetChannelId
          );
          if (ch !== null) {
            this.snapshot.dndCurrentlyMuted = BusinessNativeBridge.guildIsDndMutedAt(
              ch.muteUntilMs,
              nowTick
            );
          }
        } else {
          const g: GuildSnapshot | null = this.findGuild(this.snapshot.dndTargetGuildId);
          if (g !== null) {
            this.snapshot.dndCurrentlyMuted = BusinessNativeBridge.guildIsDndMutedAt(
              g.muteUntilMs,
              nowTick
            );
          }
        }
      }
      this.refreshRailModel();
      this.refreshChannelTreeModel();
      this.emitSnapshot();
      this.scheduleNextDndExpiryRefresh();
    }, delayMs);
  }

  private putChannelMessagesBounded(channelId: string, messages: Array<ChannelMessage>): void {
    const cleanId: string = channelId.trim();
    if (cleanId.length === 0) {
      return;
    }
    let bounded: Array<ChannelMessage> = messages;
    if (messages.length > MAX_MESSAGES_PER_CONVERSATION) {
      const sorted: Array<ChannelMessage> = [];
      for (let i: number = 0; i < messages.length; i++) {
        sorted.push(messages[i]);
      }
      sorted.sort((a: ChannelMessage, b: ChannelMessage): number => a.seq - b.seq);
      bounded = sorted.slice(sorted.length - MAX_MESSAGES_PER_CONVERSATION);
    }
    this.messagesByChannel.delete(cleanId);
    this.messagesByChannel.set(cleanId, bounded);
    this.evictInactiveChannelCachesLru();
  }

  private touchChannelMessagesLru(channelId: string): void {
    const cleanId: string = channelId.trim();
    if (cleanId.length === 0) {
      return;
    }
    const existing: Array<ChannelMessage> | undefined = this.messagesByChannel.get(cleanId);
    if (existing !== undefined) {
      this.messagesByChannel.delete(cleanId);
      this.messagesByChannel.set(cleanId, existing);
    }
  }

  private evictInactiveChannelCachesLru(): void {
    const activeTextId: string =
      this.snapshot.selectedTextChannel !== null ? this.snapshot.selectedTextChannel.channelId : '';
    const activeVoiceId: string = this.snapshot.activeVoiceChannelId;
    const inactiveKeys: Array<string> = [];
    this.messagesByChannel.forEach((_list: Array<ChannelMessage>, key: string): void => {
      if (key !== activeTextId && key !== activeVoiceId) {
        inactiveKeys.push(key);
      }
    });
    const excess: number = inactiveKeys.length - MAX_INACTIVE_CONVERSATION_CACHES;
    for (let i: number = 0; i < excess; i++) {
      this.messagesByChannel.delete(inactiveKeys[i]);
      this.channelHistory.forget(inactiveKeys[i]);
    }
  }

  private putDmMessagesBounded(threadId: string, messages: Array<DmMessage>): void {
    const cleanId: string = threadId.trim();
    if (cleanId.length === 0) {
      return;
    }
    let bounded: Array<DmMessage> = messages;
    if (messages.length > MAX_MESSAGES_PER_CONVERSATION) {
      const sorted: Array<DmMessage> = [];
      for (let i: number = 0; i < messages.length; i++) {
        sorted.push(messages[i]);
      }
      sorted.sort((a: DmMessage, b: DmMessage): number => a.seq - b.seq);
      bounded = sorted.slice(sorted.length - MAX_MESSAGES_PER_CONVERSATION);
    }
    this.messagesByDmThread.delete(cleanId);
    this.messagesByDmThread.set(cleanId, bounded);
    this.evictInactiveDmCachesLru();
  }

  private touchDmMessagesLru(threadId: string): void {
    const cleanId: string = threadId.trim();
    if (cleanId.length === 0) {
      return;
    }
    const existing: Array<DmMessage> | undefined = this.messagesByDmThread.get(cleanId);
    if (existing !== undefined) {
      this.messagesByDmThread.delete(cleanId);
      this.messagesByDmThread.set(cleanId, existing);
    }
  }

  private evictInactiveDmCachesLru(): void {
    const activeDmId: string =
      this.snapshot.selectedDmThread !== null ? this.snapshot.selectedDmThread.threadId : '';
    const inactiveKeys: Array<string> = [];
    this.messagesByDmThread.forEach((_list: Array<DmMessage>, key: string): void => {
      if (key !== activeDmId) {
        inactiveKeys.push(key);
      }
    });
    const excess: number = inactiveKeys.length - MAX_INACTIVE_CONVERSATION_CACHES;
    for (let i: number = 0; i < excess; i++) {
      this.messagesByDmThread.delete(inactiveKeys[i]);
      this.dmHistory.forget(inactiveKeys[i]);
    }
  }

  public resetForLogout(): void {
    this.sessionEpoch += 1;
    this.retireMessageHistory();
    this.clearDndExpiryTimer();
    this.boundSessionToken = '';
    this.sessionUserId = '';
    this.sessionNickname = '';
    this.activeAudioPrefsServerUrl = '';
    this.activeAudioPrefsUserId = '';
    this.resetVoiceRequests();
    if (!this.wsBound) this.unbindVoiceEngine();
    this.activeVoiceRoomName = '';
    this.pendingVoiceJoinGuildId = '';
    this.pendingVoiceJoinChannelId = '';
    this.rollbackIfVoiceJoinFails = false;
    this.pendingVoiceRemovals.clear();
    this.pendingPeerDepartures = null;
    this.participantLocalVolumes.clear();
    this.participantLocalMutes.clear();
    this.meetingEngine.clearParticipantLocalAudioGains();
    this.guilds = [];
    this.dmThreads = [];
    this.membersByGuild.clear();
    this.messagesByChannel.clear();
    this.messagesByDmThread.clear();
    this.overlayMessages = [];
    this.speakingIdentities.clear();
    this.stageSelectedFocusUserId = '';
    this.snapshot = this.createInitialSnapshot();
    this.refreshAllModels();
    this.emitSnapshot();
  }

  private reloadAccountScopedParticipantAudioPrefs(serverUrl: string, userId: string): void {
    this.participantLocalVolumes.clear();
    this.participantLocalMutes.clear();
    this.meetingEngine.clearParticipantLocalAudioGains();
    this.activeAudioPrefsServerUrl = serverUrl.trim();
    this.activeAudioPrefsUserId = userId.trim();
    if (
      this.audioPrefsStore === null ||
      this.activeAudioPrefsServerUrl.length === 0 ||
      this.activeAudioPrefsUserId.length === 0
    ) {
      return;
    }
    const saved: Array<ParticipantLocalAudioPref> = this.audioPrefsStore.loadParticipantAudioPrefs(
      this.activeAudioPrefsServerUrl,
      this.activeAudioPrefsUserId
    );
    for (let i: number = 0; i < saved.length; i++) {
      const entry: ParticipantLocalAudioPref = saved[i];
      const uid: string = entry.userId.trim();
      if (uid.length === 0) {
        continue;
      }
      const clampedVol: number = BusinessNativeBridge.guildClampParticipantVolumePercent(
        entry.volumePercent
      );
      const muted: boolean = entry.locallyMuted === true;
      if (clampedVol !== 100) {
        this.participantLocalVolumes.set(uid, clampedVol);
      }
      if (muted) {
        this.participantLocalMutes.add(uid);
      }
      this.meetingEngine.setParticipantLocalAudioGain(uid, clampedVol, muted);
    }
  }

  private persistAccountScopedParticipantAudioPrefs(): void {
    if (
      this.audioPrefsStore === null ||
      this.activeAudioPrefsServerUrl.length === 0 ||
      this.activeAudioPrefsUserId.length === 0
    ) {
      return;
    }
    const allIds: Set<string> = new Set<string>();
    this.participantLocalVolumes.forEach((_vol: number, uid: string): void => {
      allIds.add(uid);
    });
    this.participantLocalMutes.forEach((uid: string): void => {
      allIds.add(uid);
    });
    const entries: Array<ParticipantLocalAudioPref> = [];
    allIds.forEach((uid: string): void => {
      const vol: number = this.getLocalVolumePercentForUser(uid);
      const muted: boolean = this.isUserLocallyMuted(uid);
      if (vol !== 100 || muted) {
        entries.push({
          userId: uid,
          volumePercent: vol,
          locallyMuted: muted
        });
      }
    });
    this.audioPrefsStore.saveParticipantAudioPrefs(
      this.activeAudioPrefsServerUrl,
      this.activeAudioPrefsUserId,
      entries
    );
  }

  private getLocalVolumePercentForUser(userId: string): number {
    const clean: string = userId.trim();
    const cached: number | undefined = this.participantLocalVolumes.get(clean);
    return cached !== undefined ? cached : 100;
  }

  private isUserLocallyMuted(userId: string): boolean {
    return this.participantLocalMutes.has(userId.trim());
  }

  private syncActiveMediaBaseUrl(fallbackBaseUrl: string = ''): string {
    const clientBase: string = this.httpClient.currentBaseUrl().trim();
    const effectiveBase: string = clientBase.length > 0 ? clientBase : fallbackBaseUrl.trim();
    if (effectiveBase.length > 0) {
      setActiveMediaServerBaseUrl(effectiveBase);
    }
    return effectiveBase;
  }

  public resolveMediaUrl(rawUrl: string): string {
    const trimmed: string = rawUrl.trim();
    if (trimmed.length === 0) {
      return '';
    }
    const baseUrl: string = this.syncActiveMediaBaseUrl();
    return resolveChannelMediaUrl(trimmed, baseUrl.length > 0 ? baseUrl : undefined);
  }

  public syncExternalProps(
    session: AuthSession | null,
    profile: UserProfile | null,
    directory: ContactDirectorySnapshot,
    presence: ContactPresenceSnapshot,
    langCode: string
  ): void {
    this.langCode = langCode;
    this.directory = directory;
    this.presence = presence;

    if (session === null || session.imToken.trim().length === 0) {
      if (
        this.boundSessionToken.length > 0 ||
        this.participantLocalVolumes.size > 0 ||
        this.participantLocalMutes.size > 0
      ) {
        this.resetForLogout();
      }
      return;
    }

    this.sessionUserId = session.userId;
    this.sessionNickname =
      profile !== null && profile.nickname.trim().length > 0
        ? profile.nickname
        : (session.nickname.trim().length > 0 ? session.nickname : session.userId);
    this.syncActiveMediaBaseUrl(session.serverBaseUrl);

    const tokenSig: string = `${session.userId}:${session.serverBaseUrl}`;
    if (tokenSig !== this.boundSessionToken) {
      this.sessionEpoch += 1;
      this.retireMessageHistory();
      this.clearDndExpiryTimer();
      this.resetVoiceRequests();
      this.activeVoiceRoomName = '';
      this.pendingVoiceJoinGuildId = '';
      this.pendingVoiceJoinChannelId = '';
      this.rollbackIfVoiceJoinFails = false;
      this.pendingVoiceRemovals.clear();
      this.pendingPeerDepartures = null;
      this.guilds = [];
      this.dmThreads = [];
      this.membersByGuild.clear();
      this.messagesByChannel.clear();
      this.messagesByDmThread.clear();
      this.overlayMessages = [];
      this.speakingIdentities.clear();
      this.snapshot = this.createInitialSnapshot();
      this.boundSessionToken = tokenSig;
      this.reloadAccountScopedParticipantAudioPrefs(session.serverBaseUrl, session.userId);
      this.reloadTemplatesCatalog(langCode);
      this.bootstrapNetworkData().catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'bootstrapNetworkData', err);
      });
    } else {
      if (this.templatesCatalog.lang !== langCode && this.snapshot.wizardOpen) {
        this.reloadTemplatesCatalog(langCode);
      }
      this.refreshFriendsAndDmModels();
      this.refreshRailModel();
      this.emitSnapshot();
    }
  }

  public async bootstrapNetworkData(): Promise<void> {
    await this.refreshMessageDirectory(true);
  }

  private async refreshMessageDirectory(bootstrap: boolean): Promise<void> {
    if (this.sessionUserId.length === 0 || this.historyDetached) return;
    // Retire the requests themselves, including ones for conversations with no cache yet.
    this.retireMessageHistory();
    this.pendingDirectory = new ChannelDirectoryChanges();
    const revision: number = this.directoryRevision;
    this.syncActiveMediaBaseUrl();
    if (bootstrap) {
      this.snapshot.loading = true;
      this.emitSnapshot();
    }
    try {
      const guildsPromise = this.httpClient.listJoinedGuilds();
      const dmsPromise = this.httpClient.listDmThreads();
      const guildsRes = await guildsPromise;
      const dmsRes = await dmsPromise;
      if (revision !== this.directoryRevision || this.pendingDirectory === null) return;
      const changes: ChannelDirectoryChanges = this.pendingDirectory;
      this.pendingDirectory = null;
      if (dmsRes.ok && dmsRes.data !== null) {
        this.applyDmDirectory(changes.mergeThreads(dmsRes.data), changes);
      }
      if (guildsRes.ok && guildsRes.data !== null) {
        this.applyGuildDirectory(changes.mergeGuilds(guildsRes.data), bootstrap);
        this.syncGuildWatchSubscriptions();
        this.scheduleNextDndExpiryRefresh();
        const voiceGuildId: string = this.snapshot.activeVoiceGuildId;
        const voiceChannelId: string = this.snapshot.activeVoiceChannelId;
        if (voiceGuildId.length > 0 && voiceChannelId.length > 0) {
          const voiceGuild: GuildSnapshot | null = this.findGuild(voiceGuildId);
          const voiceChannel: GuildChannel | null = this.findChannel(voiceGuildId, voiceChannelId);
          if (voiceGuild === null || voiceChannel === null) {
            // The new directory already selected a replacement, so don't start a second page request.
            if (this.snapshot.centerPaneMode === 'voice_stage') {
              this.snapshot.centerPaneMode = this.snapshot.friendsRailSelected ? 'friends_list' : 'text_channel';
            }
            await this.leaveActiveVoice(false);
            if (revision !== this.directoryRevision) return;
          } else {
            this.snapshot.activeVoiceGuildName = voiceGuild.name;
            this.snapshot.activeVoiceChannelName = voiceChannel.name;
          }
        }
      }

      this.snapshot.loading = false;
      this.refreshAllModels();
      this.emitSnapshot();
      if (revision !== this.directoryRevision) return;
      await this.refreshVisibleMessagePages();
    } finally {
      if (revision === this.directoryRevision) this.pendingDirectory = null;
      if (revision === this.directoryRevision && this.snapshot.loading) {
        this.snapshot.loading = false;
        this.emitSnapshot();
      }
    }
  }

  private applyDmDirectory(threads: Array<DmThread>, changes: ChannelDirectoryChanges): void {
    this.dmHistory.clear();
    this.dmThreads = threads;
    const selected: DmThread | null = this.snapshot.selectedDmThread;
    let active: DmThread | null = null;
    for (let i: number = 0; i < threads.length; i++) {
      const thread: DmThread = threads[i];
      if (selected !== null && thread.threadId === selected.threadId && thread.peerUserId === selected.peerUserId) {
        thread.lastReadSeq = Math.max(thread.lastReadSeq, selected.lastReadSeq);
        if (thread.lastReadSeq >= thread.lastSeq) thread.unreadCount = 0;
        active = copyDmThread(thread);
      }
    }
    this.snapshot.selectedDmThread = active;
    if (active === null && this.snapshot.centerPaneMode === 'dm_chat') {
      this.snapshot.centerPaneMode = 'friends_list';
    }
    this.messagesByDmThread.forEach((_rows: Array<DmMessage>, key: string): void => {
      if (!changes.hasThread(key) && (active === null || key !== active.threadId)) {
        this.messagesByDmThread.delete(key);
      }
    });
  }

  private applyGuildDirectory(guilds: Array<GuildSnapshot>, bootstrap: boolean): void {
    this.channelHistory.clear();
    this.guilds = guilds;
    this.membersByGuild.forEach((_rows: Array<GuildMember>, key: string): void => {
      if (this.findGuild(key) === null) this.membersByGuild.delete(key);
    });
    const previousGuildId: string = this.snapshot.selectedGuild?.guildId ?? '';
    const previousTextId: string = this.snapshot.selectedTextChannel?.channelId ?? '';
    const guild: GuildSnapshot | null = this.findGuild(previousGuildId) ?? (guilds.length > 0 ? guilds[0] : null);
    let text: GuildChannel | null = null;
    if (guild !== null) {
      for (let i: number = 0; i < guild.channels.length; i++) {
        const ch: GuildChannel = guild.channels[i];
        if (ch.kind !== 'text') continue;
        if (text === null) text = ch;
        if (previousGuildId === guild.guildId && previousTextId === ch.channelId) {
          text = ch;
          break;
        }
      }
    }
    this.snapshot.selectedGuild = guild === null ? null : copyGuildSnapshot(guild);
    this.snapshot.selectedTextChannel = text === null ? null : copyGuildChannel(text);
    this.snapshot.lastTextChannelId = text?.channelId ?? '';
    this.snapshot.lastTextChannelName = text?.name ?? '';
    if (guild === null || text === null || guild.guildId !== previousGuildId || text.channelId !== previousTextId) {
      this.snapshot.replyDraft = null;
      this.resetTextOverlay();
    }
    if (guild === null) {
      this.snapshot.friendsRailSelected = true;
      this.snapshot.centerPaneMode = this.snapshot.selectedDmThread !== null ? 'dm_chat' : 'friends_list';
    } else {
      if (bootstrap && previousGuildId.length === 0 && this.snapshot.selectedDmThread === null) {
        this.snapshot.friendsRailSelected = false;
        this.snapshot.centerPaneMode = 'text_channel';
      }
      if (previousGuildId !== guild.guildId) {
        this.loadGuildMembersAsync(guild.guildId).catch((err: Object): void => {
          CohavoraLogger.warn(LOG_TAG, 'directory.loadMembers', err);
        });
      }
    }
    const activeTextId: string = this.snapshot.lastTextChannelId;
    const activeGuildId: string = this.snapshot.selectedGuild?.guildId ?? '';
    const activeVoiceId: string = this.snapshot.activeVoiceChannelId;
    this.messagesByChannel.forEach((rows: Array<ChannelMessage>, key: string): void => {
      const owner: string = key === activeTextId ? activeGuildId :
        (key === activeVoiceId ? this.snapshot.activeVoiceGuildId : '');
      if (owner.length === 0 || this.findChannel(owner, key) === null ||
        rows.some((row: ChannelMessage): boolean => row.guildId !== owner)) {
        this.messagesByChannel.delete(key);
      }
    });
  }

  private async refreshVisibleMessagePages(): Promise<void> {
    const requests: Array<Promise<void>> = [];
    const text: GuildChannel | null = this.snapshot.selectedTextChannel;
    const guild: GuildSnapshot | null = this.snapshot.selectedGuild;
    const dm: DmThread | null = this.snapshot.selectedDmThread;
    if (text !== null && guild !== null && !this.snapshot.friendsRailSelected &&
      this.snapshot.centerPaneMode === 'text_channel' && !this.channelHistory.hasPending(text.channelId)) {
      requests.push(this.loadChannelHistoryAsync(guild.guildId, text.channelId));
    }
    if (dm !== null && this.isViewingDm(dm.threadId) && !this.dmHistory.hasPending(dm.threadId)) {
      requests.push(this.loadDmHistoryAsync(dm.threadId));
    }
    if (this.snapshot.voiceSideChatVisible && this.snapshot.activeVoiceGuildId.length > 0 &&
      this.snapshot.activeVoiceChannelId.length > 0 && !this.channelHistory.hasPending(this.snapshot.activeVoiceChannelId)) {
      requests.push(this.loadChannelHistoryAsync(this.snapshot.activeVoiceGuildId, this.snapshot.activeVoiceChannelId, true));
    }
    await Promise.all(requests);
  }

  private collectJoinedGuildIds(): Array<string> {
    const ids: Array<string> = [];
    for (let i: number = 0; i < this.guilds.length; i++) {
      ids.push(this.guilds[i].guildId);
    }
    return ids;
  }

  private syncGuildWatchSubscriptions(): void {
    this.eventStream.sendGuildWatch(this.collectJoinedGuildIds());
    if (this.eventStream.getState() === EventStreamConnectionState.DISCONNECTED) {
      this.eventStream.reconnectNow(false);
    }
  }

  // --- Navigation & Layout ---

  public setCompactShowSidebar(showSidebar: boolean): void {
    if (this.snapshot.compactShowSidebar !== showSidebar) {
      this.snapshot.compactShowSidebar = showSidebar;
      this.emitSnapshot();
    }
  }

  public selectFriendsDmPane(): void {
    this.dmOpenRevision++;
    this.snapshot.friendsRailSelected = true;
    this.resetTextOverlay();
    const selected: DmThread | null = this.snapshot.selectedDmThread;
    const thread: DmThread | undefined = selected === null ? undefined :
      this.dmThreads.find((item: DmThread): boolean =>
        item.threadId === selected.threadId && item.peerUserId === selected.peerUserId);
    this.snapshot.selectedDmThread = thread === undefined ? null : copyDmThread(thread);
    this.snapshot.centerPaneMode = thread === undefined ? 'friends_list' : 'dm_chat';
    if (thread !== undefined && this.isViewingDm(thread.threadId)) {
      this.touchDmMessagesLru(thread.threadId);
      const rows: Array<DmMessage> = this.messagesByDmThread.get(thread.threadId) ?? [];
      let visibleSeq: number = 0;
      for (let i: number = 0; i < rows.length; i++) {
        if (rows[i].threadId === thread.threadId) visibleSeq = Math.max(visibleSeq, rows[i].seq);
      }
      this.markDmRead(thread.threadId, visibleSeq);
      if (!this.dmHistory.hasPending(thread.threadId) && (rows.length === 0 || visibleSeq < thread.lastSeq)) {
        this.loadDmHistoryAsync(thread.threadId).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'selectFriendsDmPane.loadHistory', err);
        });
      }
    }
    this.refreshDmMessagesModel();
    this.refreshRailModel();
    this.refreshFriendsAndDmModels();
    this.emitSnapshot();
  }

  public setFriendFilter(filter: FriendFilterKind): void {
    this.snapshot.friendFilter = filter;
    this.snapshot.showAddFriendBar = false;
    this.dmOpenRevision++;
    this.snapshot.selectedDmThread = null;
    this.snapshot.centerPaneMode = 'friends_list';
    this.snapshot.compactShowSidebar = false;
    this.refreshFriendsAndDmModels();
    this.emitSnapshot();
  }

  public toggleAddFriendBar(): void {
    this.snapshot.showAddFriendBar = !this.snapshot.showAddFriendBar;
    this.dmOpenRevision++;
    this.snapshot.selectedDmThread = null;
    this.snapshot.centerPaneMode = 'friends_list';
    this.snapshot.compactShowSidebar = false;
    this.refreshFriendsAndDmModels();
    this.emitSnapshot();
  }

  public setSidebarSearchQuery(query: string): void {
    this.snapshot.sidebarSearchQuery = query;
    if (this.snapshot.friendsRailSelected) {
      this.refreshFriendsAndDmModels();
    } else {
      this.refreshChannelTreeModel();
    }
    this.emitSnapshot();
  }

  public selectGuild(guildId: string, keepSidebarInCompact: boolean = true): void {
    const guild: GuildSnapshot | null = this.findGuild(guildId);
    if (guild === null) {
      return;
    }
    this.dmOpenRevision++;
    this.snapshot.friendsRailSelected = false;
    this.snapshot.selectedGuild = copyGuildSnapshot(guild);
    this.snapshot.sidebarSearchQuery = '';
    this.snapshot.replyDraft = null;
    this.resetTextOverlay();
    if (keepSidebarInCompact) {
      this.snapshot.compactShowSidebar = true;
    }

    let firstText: GuildChannel | null = null;
    for (let i: number = 0; i < guild.channels.length; i++) {
      if (guild.channels[i].kind === 'text') {
        firstText = copyGuildChannel(guild.channels[i]);
        break;
      }
    }

    if (firstText === null) {
      this.snapshot.selectedTextChannel = null;
      this.snapshot.lastTextChannelId = '';
      this.snapshot.lastTextChannelName = '';
    }
    if (
      this.snapshot.activeVoiceGuildId === guildId &&
      this.snapshot.activeVoiceChannelId.length > 0 &&
      firstText === null
    ) {
      this.snapshot.centerPaneMode = 'voice_stage';
    } else if (firstText !== null) {
      this.snapshot.selectedTextChannel = firstText;
      this.snapshot.lastTextChannelId = firstText.channelId;
      this.snapshot.lastTextChannelName = firstText.name;
      this.snapshot.centerPaneMode = 'text_channel';
      this.loadChannelHistoryAsync(guild.guildId, firstText.channelId).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'selectGuild.loadHistory', err);
      });
    }

    this.loadGuildMembersAsync(guild.guildId).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'selectGuild.loadMembers', err);
    });

    this.refreshAllModels();
    this.emitSnapshot();
  }

  /**
   * Single-click on a text channel switches the center pane to Fig 1 Text Channel view
   * WITHOUT disconnecting the active voice session!
   */
  public selectTextChannel(channelId: string, password: string = ''): void {
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    if (g === null) {
      return;
    }
    const ch: GuildChannel | null = this.findChannel(g.guildId, channelId);
    if (ch === null || ch.kind !== 'text') {
      return;
    }
    this.dmOpenRevision++;
    this.snapshot.selectedTextChannel = copyGuildChannel(ch);
    this.snapshot.lastTextChannelId = ch.channelId;
    this.snapshot.lastTextChannelName = ch.name;
    this.snapshot.centerPaneMode = 'text_channel';
    this.snapshot.compactShowSidebar = false;
    this.snapshot.replyDraft = null;
    this.resetTextOverlay();

    this.touchChannelMessagesLru(ch.channelId);
    this.refreshRailModel();
    this.refreshChannelTreeModel();
    this.refreshTextChannelMessagesModel();
    this.loadChannelHistoryAsync(g.guildId, ch.channelId, false, password).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'selectTextChannel.loadHistory', err);
    });
    this.emitSnapshot();
  }

  /**
   * Single-click on a voice channel collapses/expands its nested online member list
   * using strictly localized incremental insertRange/removeRange on CohavoraLazyDataSource.
   */
  public toggleVoiceChannelCollapsed(channelId: string): void {
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    if (g === null) {
      return;
    }
    const nextCollapsed: boolean = this.channelTreeModel.toggleVoiceChannelCollapsedIncremental(channelId);
    const liveGuild: GuildSnapshot | null = this.findGuild(g.guildId);
    if (liveGuild !== null) {
      for (let i: number = 0; i < liveGuild.channels.length; i++) {
        if (liveGuild.channels[i].channelId === channelId) {
          liveGuild.channels[i].collapsed = nextCollapsed;
          this.pendingDirectory?.notePreferences(g.guildId, channelId, { collapsed: nextCollapsed });
          break;
        }
      }
    }
    this.httpClient.setGuildPref({
      guildId: g.guildId,
      channelId: channelId,
      collapsed: nextCollapsed
    }).catch((err: Object) => {
      CohavoraLogger.debug(LOG_TAG, 'setGuildPref.collapsed', CohavoraLogger.formatSafeError(err));
    });
  }

  public toggleTreeSectionHeader(kind: ChannelTreeRowKind, sectionChannelId: string = ''): void {
    const nextCollapsed: boolean = this.channelTreeModel.toggleSectionCollapsed(kind, sectionChannelId);
    const cleanCatId: string = sectionChannelId.trim();
    if (
      kind === ChannelTreeRowKind.CATEGORY_HEADER &&
      cleanCatId.length > 0 &&
      this.snapshot.selectedGuild !== null
    ) {
      const gId: string = this.snapshot.selectedGuild.guildId;
      const liveGuild: GuildSnapshot | null = this.findGuild(gId);
      if (liveGuild !== null) {
        for (let i: number = 0; i < liveGuild.channels.length; i++) {
          if (liveGuild.channels[i].channelId === cleanCatId) {
            liveGuild.channels[i].collapsed = nextCollapsed;
            this.pendingDirectory?.notePreferences(gId, cleanCatId, { collapsed: nextCollapsed });
            break;
          }
        }
      }
      this.httpClient.setGuildPref({
        guildId: gId,
        channelId: cleanCatId,
        collapsed: nextCollapsed
      }).catch((err: Object) => {
        CohavoraLogger.debug(LOG_TAG, 'setGuildPref.categoryCollapsed', CohavoraLogger.formatSafeError(err));
      });
    }
    this.refreshChannelTreeModel();
  }

  public returnFromVoiceStageToLastTextChannel(): void {
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    if (g !== null && this.snapshot.lastTextChannelId.length > 0) {
      const target: GuildChannel | null = this.findChannel(g.guildId, this.snapshot.lastTextChannelId);
      if (target !== null && target.kind === 'text') {
        this.selectTextChannel(target.channelId);
        return;
      }
    }
    if (g !== null) {
      for (let i: number = 0; i < g.channels.length; i++) {
        if (g.channels[i].kind === 'text') {
          this.selectTextChannel(g.channels[i].channelId);
          return;
        }
      }
    }
    this.snapshot.centerPaneMode = 'text_channel';
    this.snapshot.compactShowSidebar = true;
    this.emitSnapshot();
  }

  public openActiveVoiceStage(): void {
    if (this.snapshot.activeVoiceGuildId.length === 0 || this.snapshot.activeVoiceChannelId.length === 0) {
      return;
    }
    if (
      this.snapshot.selectedGuild === null ||
      this.snapshot.selectedGuild.guildId !== this.snapshot.activeVoiceGuildId
    ) {
      const g: GuildSnapshot | null = this.findGuild(this.snapshot.activeVoiceGuildId);
      if (g !== null) {
        this.snapshot.friendsRailSelected = false;
        this.snapshot.selectedGuild = copyGuildSnapshot(g);
      }
    }
    this.dmOpenRevision++;
    this.resetTextOverlay();
    this.snapshot.centerPaneMode = 'voice_stage';
    this.snapshot.compactShowSidebar = false;
    this.refreshVoiceStageProjection();
    this.refreshRailModel();
    this.refreshChannelTreeModel();
    this.emitSnapshot();
  }

  // --- Voice Connection & 3-Layer Bottom Voice Console ---

  private async ensureMediaPermissions(needMic: boolean, needCamera: boolean): Promise<boolean> {
    const perms: Array<'ohos.permission.MICROPHONE' | 'ohos.permission.CAMERA'> = [];
    if (needMic) {
      perms.push('ohos.permission.MICROPHONE');
    }
    if (needCamera) {
      perms.push('ohos.permission.CAMERA');
    }
    if (perms.length === 0) {
      return true;
    }
    const ctx: common.UIAbilityContext | null = this.uiContextGetter !== null ? this.uiContextGetter() : null;
    if (ctx === null) {
      return false;
    }
    try {
      const mgr = abilityAccessCtrl.createAtManager();
      const res = await mgr.requestPermissionsFromUser(ctx, perms);
      for (let i: number = 0; i < res.authResults.length; i++) {
        if (res.authResults[i] !== 0) {
          return false;
        }
      }
      return true;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'ensureMediaPermissions', err as Object);
      return false;
    }
  }

  /**
   * Double-click on a voice channel (or tap Join/Stage capsule or Invite Card):
   * Calls POST /guild/join_voice first to confirm admission before tearing down any prior room,
   * connects LiveKit via MeetingRoomEngine + MeetingContinuousTask, and opens the Fig 2 Voice Stage.
   */
  public async joinOrOpenVoiceStage(
    guildId: string,
    channelId: string,
    initialWatchUserId: string = '',
    password: string = ''
  ): Promise<void> {
    const cleanGuildId: string = guildId.trim();
    const cleanChannelId: string = channelId.trim();
    const cleanWatchUid: string = initialWatchUserId.trim();
    if (cleanGuildId.length === 0 || cleanChannelId.length === 0) {
      return;
    }

    if (this.hostCallbacks.hasActiveDirectCall()) {
      this.hostCallbacks.onShowToast(
        ChannelStrings.tr('ch_voice_blocked_by_call', this.langCode)
      );
      return;
    }

    if (this.snapshot.voiceConnecting) return;
    const epoch: number = this.sessionEpoch;
    const operation: number = ++this.voiceOperation;
    const current = (): boolean => epoch === this.sessionEpoch && operation === this.voiceOperation;
    const takenByCall = (admitted: boolean): boolean => {
      if (!this.hostCallbacks.hasActiveDirectCall()) return false;
      this.voiceOperation++;
      if (admitted) {
        this.leaveVoiceTarget(cleanGuildId, cleanChannelId);
        if (this.snapshot.activeVoiceGuildId === cleanGuildId && this.snapshot.activeVoiceChannelId === cleanChannelId) {
          this.retireVoiceRoom(cleanGuildId, cleanChannelId);
        }
      }
      this.failVoiceAdmission(ChannelStrings.tr('ch_voice_blocked_by_call', this.langCode));
      return true;
    };
    let guild: GuildSnapshot | null = this.findGuild(cleanGuildId);
    if (guild === null) {
      // The call host must be able to cancel the invitation before a voice seat exists.
      this.snapshot.voiceConnecting = true;
      this.emitSnapshot();
      if (!current()) return;
      const joinGuildRes = await this.httpClient.joinGuildByInvite(cleanGuildId);
      if (!current() || takenByCall(false)) return;
      if (joinGuildRes.ok && joinGuildRes.data !== null) {
        this.upsertGuildSnapshot(joinGuildRes.data);
        guild = joinGuildRes.data;
      } else {
        this.failVoiceAdmission(joinGuildRes.errMsg);
        return;
      }
    }
    if (guild === null) {
      return;
    }

    if (
      this.snapshot.voiceConnected &&
      this.snapshot.activeVoiceGuildId === cleanGuildId &&
      this.snapshot.activeVoiceChannelId === cleanChannelId
    ) {
      if (cleanWatchUid.length > 0) {
        this.stageSelectedFocusUserId = cleanWatchUid;
      } else if (!this.snapshot.voiceSideChatVisible) {
        this.snapshot.voiceSideChatVisible = true;
        this.loadChannelHistoryAsync(cleanGuildId, cleanChannelId, true).catch(() => {});
      }
      this.openActiveVoiceStage();
      return;
    }

    this.pendingVoiceJoinGuildId = cleanGuildId;
    this.pendingVoiceJoinChannelId = cleanChannelId;
    this.pendingVoiceRemovals.clear();
    this.pendingPeerDepartures = new Map<string, number>();
    this.snapshot.voiceConnecting = true;
    if (this.pttPressed) {
      this.setPttTransmitting(false).catch((err: Object): void => {
        CohavoraLogger.warn(LOG_TAG, 'switchVoiceMic', err);
      });
    }
    this.emitSnapshot();

    // Leave identifies the seat only by guild/channel. Never let an already
    // submitted leave race a new admission to that same seat.
    const target: string = this.voiceTargetKey(cleanGuildId, cleanChannelId);
    const leaving = this.pendingVoiceLeaves.get(target);
    if (leaving !== undefined) await leaving;
    if (!current() || takenByCall(false)) return;

    const hadPrevVoice: boolean =
      this.activeVoiceRoomName.length > 0 &&
      this.snapshot.activeVoiceGuildId.length > 0 &&
      this.snapshot.activeVoiceChannelId.length > 0;
    const prevVoiceGuildId: string = this.snapshot.activeVoiceGuildId;
    const prevVoiceChannelId: string = this.snapshot.activeVoiceChannelId;

    const targetChannel: GuildChannel | null = this.findChannel(cleanGuildId, cleanChannelId);
    const channelName: string = targetChannel !== null ? targetChannel.name : cleanChannelId;

    // Admission is muted until capture and publication have both succeeded.
    const res = await this.httpClient.joinGuildVoice(
      cleanGuildId, cleanChannelId, true, this.snapshot.voiceAudioState.selfDeafened, password
    );
    if (!current()) {
      if (epoch !== this.sessionEpoch || !res.ok) return;
      // The first hangup may have reached the server before the cancelled join.
      const priorLeave = this.pendingVoiceLeaves.get(target);
      if (priorLeave !== undefined) await priorLeave;
      if (epoch !== this.sessionEpoch) return;
      if (this.pendingVoiceJoinGuildId === cleanGuildId && this.pendingVoiceJoinChannelId === cleanChannelId) {
        this.rollbackIfVoiceJoinFails = true;
      } else if (this.snapshot.activeVoiceGuildId !== cleanGuildId || this.snapshot.activeVoiceChannelId !== cleanChannelId) {
        this.leaveVoiceTarget(cleanGuildId, cleanChannelId);
      }
      return;
    }
    if (takenByCall(res.ok)) return;
    if (!res.ok || res.data === null) {
      this.failVoiceAdmission(res.errMsg);
      return;
    }

    const creds = res.data;
    const admitted: VoiceMemberState | undefined = creds.voiceStates.find((member: VoiceMemberState): boolean =>
      member.userId === this.sessionUserId && member.guildId === cleanGuildId && member.channelId === cleanChannelId);
    const joinedAt: number = admitted === undefined ? 0 : admitted.joinedAtMs;
    // Do not revoke the previous room for a target already removed by the server.
    if (this.removedBeforeVoiceBinding(joinedAt)) return;

    // Target admission succeeded: tear down prior local room cleanly before connecting new room.
    if (hadPrevVoice && this.activeVoiceRoomName.length > 0) {
      this.retireVoiceRoom(prevVoiceGuildId, prevVoiceChannelId);
      await this.meetingEngine.leaveMeeting('channel_voice_switch');
      if (!current() || takenByCall(true)) return;
      if (this.removedBeforeVoiceBinding(joinedAt)) return;
    }

    const liveGuild: GuildSnapshot | null = this.findGuild(cleanGuildId);
    if (liveGuild !== null && creds.voiceStates.length > 0) {
      this.replaceChannelVoiceStates(liveGuild, cleanChannelId, creds.voiceStates, joinedAt);
    }
    this.pendingPeerDepartures = null;

    this.dmOpenRevision++;
    this.activeVoiceRoomName = creds.roomName.trim();
    this.activeVoiceJoinedAtMs = joinedAt;
    this.snapshot.activeVoiceGuildId = cleanGuildId;
    this.snapshot.activeVoiceGuildName = guild.name;
    this.snapshot.activeVoiceChannelId = cleanChannelId;
    this.snapshot.activeVoiceChannelName = channelName;
    this.stageSelectedFocusUserId = cleanWatchUid;
    this.snapshot.friendsRailSelected = false;
    this.snapshot.selectedGuild = copyGuildSnapshot(liveGuild !== null ? liveGuild : guild);
    this.resetTextOverlay();
    this.snapshot.centerPaneMode = 'voice_stage';
    this.snapshot.compactShowSidebar = false;
    this.emitSnapshot();

    if (!current() || takenByCall(true)) return;
    let connectedOk: boolean = false;
    try {
      connectedOk = await this.meetingEngine.joinMeeting({
        meetingId: creds.roomName,
        meetingNumber: cleanChannelId,
        title: `${guild.name} · ${channelName}`,
        livekitUrl: creds.livekitUrl,
        livekitToken: creds.token,
        localIdentity: this.sessionUserId,
        localName: this.sessionNickname,
        hostIdentity: guild.ownerUserId,
        initialMicOn: false,
        initialCameraOn: false,
        e2eeEnabled: false,
        e2eePassphrase: ''
      });
    } catch (joinErr) {
      CohavoraLogger.warn(LOG_TAG, 'joinVoice.meetingEngine', joinErr as Object);
      connectedOk = false;
    }

    if (!current()) return;
    if (!this.isMatchingActiveVoiceEngineRoom(this.meetingEngine.getState()) && takenByCall(true)) return;
    if (!connectedOk) {
      await this.leaveActiveVoice();
      if (epoch === this.sessionEpoch && !this.isVoiceActiveOrConnecting()) {
        this.hostCallbacks.onShowToast(AppStrings.get('error_media_join'));
      }
      return;
    }

    this.voiceRoomGeneration = this.meetingEngine.getRoomGeneration();
    this.meetingEngine.setAudioOutputDeafened(this.snapshot.voiceAudioState.selfDeafened);
    this.applyAiDenoiseToEngine(this.snapshot.aiDenoiseActive);
    this.handleMeetingEngineState(this.meetingEngine.getState());
    this.loadChannelHistoryAsync(cleanGuildId, cleanChannelId, true).catch((err: Object) => {
      CohavoraLogger.debug(LOG_TAG, 'joinVoice.sideChatHistory', CohavoraLogger.formatSafeError(err));
    });
    this.refreshAllModels();
    this.emitSnapshot();
  }

  public async drainActiveVoiceBeforeAppRestart(timeoutMs: number = 600): Promise<void> {
    await this.leaveActiveVoice(false, timeoutMs);
  }

  private resetVoiceRequests(): void {
    this.voiceRoomGeneration = 0;
    this.activeVoiceJoinedAtMs = 0;
    this.voiceAudioRevision += 1;
    this.voiceWriteRevision += 1;
    this.pttPressed = false;
    this.lastVoiceFlags = '';
    this.voiceStateWrite = Promise.resolve();
    this.latestEngineState = createInitialMeetingUiState();
  }

  private retireVoiceRoom(guildId: string, channelId: string): void {
    this.channelHistory.forget(channelId);
    this.activeVoiceRoomName = '';
    this.resetVoiceRequests();
    this.snapshot.voiceAllMembersOpen = false;
    this.snapshot.voiceSideChatVisible = false;
    this.snapshot.linkDetailsOpen = false;
    this.snapshot.voiceConnected = false;
    this.snapshot.voiceRoomHandle = 0;
    this.snapshot.activeVoiceGuildId = '';
    this.snapshot.activeVoiceGuildName = '';
    this.snapshot.activeVoiceChannelId = '';
    this.snapshot.activeVoiceChannelName = '';
    this.snapshot.screenSharingLocal = false;
    this.snapshot.cameraOnLocal = false;
    this.snapshot.recordingActive = false;
    this.snapshot.pttTransmitting = false;
    this.snapshot.qosSnapshot = createEmptyQosSnapshot();
    this.stageSelectedFocusUserId = '';
    this.speakingIdentities.clear();
    const guild: GuildSnapshot | null = this.findGuild(guildId);
    if (guild !== null) {
      guild.voiceStates = guild.voiceStates.filter((member: VoiceMemberState): boolean =>
        member.userId !== this.sessionUserId || member.channelId !== channelId);
      this.syncSelectedGuildFromMaster(guildId);
    }
    this.refreshVoiceStageProjection();
    this.hostCallbacks.onSyncContinuousVoiceTask(false, '', '', false, true);
  }

  private removedBeforeVoiceBinding(joinedAt: number): boolean {
    if (joinedAt <= 0 || !this.pendingVoiceRemovals.has(joinedAt)) return false;
    this.failVoiceAdmission(AppStrings.get('error_media_join'));
    return true;
  }

  private failVoiceAdmission(message: string): void {
    this.clearVoiceJoin();
    this.snapshot.voiceConnecting = this.activeVoiceRoomName.length > 0 && !this.snapshot.voiceConnected;
    if (!this.wsBound && !this.isVoiceActiveOrConnecting()) this.unbindVoiceEngine();
    this.hostCallbacks.onShowToast(message);
    if (!this.isVoiceActiveOrConnecting() && this.snapshot.centerPaneMode === 'voice_stage') {
      this.returnFromVoiceStageToLastTextChannel();
    } else {
      this.emitSnapshot();
    }
  }

  private voiceTargetKey(guildId: string, channelId: string): string {
    // The binding is server + user, independent of credential rotation. A leave
    // can still be in flight after logout stops waiting for its response.
    return JSON.stringify([this.boundSessionToken, guildId, channelId]);
  }

  private leaveVoiceTarget(guildId: string, channelId: string): Promise<void> {
    const target: string = this.voiceTargetKey(guildId, channelId);
    const pending = this.pendingVoiceLeaves.get(target);
    if (pending !== undefined) return pending;
    const leave: Promise<void> = this.httpClient.leaveGuildVoice(guildId, channelId)
      .then((): void => {})
      .catch((err: Object): void => {
        CohavoraLogger.debug(LOG_TAG, 'leaveGuildVoice', CohavoraLogger.formatSafeError(err));
      });
    this.pendingVoiceLeaves.set(target, leave);
    leave.then((): void => {
      if (this.pendingVoiceLeaves.get(target) === leave) this.pendingVoiceLeaves.delete(target);
    });
    return leave;
  }

  private clearVoiceJoin(): void {
    if (this.rollbackIfVoiceJoinFails &&
      (this.pendingVoiceJoinGuildId !== this.snapshot.activeVoiceGuildId ||
        this.pendingVoiceJoinChannelId !== this.snapshot.activeVoiceChannelId)) {
      this.leaveVoiceTarget(this.pendingVoiceJoinGuildId, this.pendingVoiceJoinChannelId);
    }
    this.rollbackIfVoiceJoinFails = false;
    this.pendingVoiceJoinGuildId = '';
    this.pendingVoiceJoinChannelId = '';
    this.pendingVoiceRemovals.clear();
    this.pendingPeerDepartures = null;
    this.snapshot.voiceConnecting = false;
  }

  private handleVoiceRoomEnded(): void {
    // Switching can evict the old room over either LiveKit or the guild stream
    // before admission resolves. Only an explicit hangup cancels the new join.
    if (this.pendingVoiceJoinChannelId.length > 0 &&
      (this.pendingVoiceJoinChannelId !== this.snapshot.activeVoiceChannelId ||
        this.pendingVoiceJoinGuildId !== this.snapshot.activeVoiceGuildId)) {
      const ownsRoom: boolean = this.isMatchingActiveVoiceEngineRoom(this.meetingEngine.getState());
      this.retireVoiceRoom(this.snapshot.activeVoiceGuildId, this.snapshot.activeVoiceChannelId);
      if (ownsRoom) {
        this.meetingEngine.leaveMeeting('channel_voice_switch').catch((err: Object): void => {
          CohavoraLogger.warn(LOG_TAG, 'voiceSwitchDisconnect', err);
        });
      }
      this.refreshAllModels();
      this.emitSnapshot();
      return;
    }
    this.leaveActiveVoice().catch((err: Object): void => {
      CohavoraLogger.warn(LOG_TAG, 'voiceDisconnect', err);
    });
  }

  public async leaveActiveVoice(
    resetCenterIfOnStage: boolean = true,
    awaitLeaveHttpTimeoutMs: number = 0
  ): Promise<void> {
    this.voiceOperation += 1;
    if (!this.isVoiceActiveOrConnecting()) return;
    const prevGuildId: string = this.snapshot.activeVoiceGuildId || this.pendingVoiceJoinGuildId;
    const prevChannelId: string = this.snapshot.activeVoiceChannelId || this.pendingVoiceJoinChannelId;
    const ownsEngine: boolean = this.activeVoiceRoomName.length > 0 &&
      (this.voiceRoomGeneration === 0 || this.isMatchingActiveVoiceEngineRoom(this.meetingEngine.getState()));
    this.clearVoiceJoin();
    if (prevGuildId.length === 0) {
      if (!this.wsBound) this.unbindVoiceEngine();
      this.emitSnapshot();
      return;
    }
    const leaveHttpPromise: Promise<void> | null = prevGuildId.length > 0 ?
      this.leaveVoiceTarget(prevGuildId, prevChannelId) : null;
    this.retireVoiceRoom(prevGuildId, prevChannelId);
    // Revoke the engine join synchronously. No room-wide cleanup may follow an
    // HTTP await, because another voice channel or a direct call may own it then.
    const leaving: Promise<void> = ownsEngine ?
      this.meetingEngine.leaveMeeting('channel_voice_hangup') : Promise.resolve();
    this.refreshAllModels();
    if (resetCenterIfOnStage && this.snapshot.centerPaneMode === 'voice_stage') {
      this.returnFromVoiceStageToLastTextChannel();
    } else {
      this.emitSnapshot();
    }
    if (!this.wsBound) this.unbindVoiceEngine();

    if (leaveHttpPromise !== null) {
      if (awaitLeaveHttpTimeoutMs > 0) {
        let timerId: number = -1;
        const timeoutGate: Promise<void> = new Promise<void>((resolve: () => void) => {
          timerId = setTimeout((): void => {
            resolve();
          }, awaitLeaveHttpTimeoutMs);
        });
        await Promise.race([leaveHttpPromise, timeoutGate]);
        if (timerId !== -1) {
          clearTimeout(timerId);
        }
      }
    }

    await leaving;
  }

  public async toggleSelfMicMute(): Promise<void> {
    const nextAudio: NativeVoiceSelfAudioState = BusinessNativeBridge.guildVoiceToggleMicMute(
      this.snapshot.voiceAudioState
    );
    this.snapshot.voiceAudioState = nextAudio;
    await this.applyVoiceSelfAudioStateToEngineAndServer();
  }

  public async toggleSelfDeafen(): Promise<void> {
    const nextAudio: NativeVoiceSelfAudioState = BusinessNativeBridge.guildVoiceToggleDeafen(
      this.snapshot.voiceAudioState
    );
    this.snapshot.voiceAudioState = nextAudio;
    await this.applyVoiceSelfAudioStateToEngineAndServer();
  }

  public async togglePushToTalkMode(): Promise<void> {
    this.snapshot.pushToTalkMode = !this.snapshot.pushToTalkMode;
    this.pttPressed = false;
    this.snapshot.pttTransmitting = false;
    await this.applyVoiceSelfAudioStateToEngineAndServer();
  }

  public async setPttTransmitting(transmitting: boolean): Promise<void> {
    if (!this.snapshot.pushToTalkMode || !this.snapshot.voiceConnected) return;
    if (transmitting && (this.snapshot.voiceConnecting || this.pttPressed || this.snapshot.voiceAudioState.selfDeafened)) return;
    this.pttPressed = transmitting;
    if (!transmitting) this.snapshot.pttTransmitting = false;
    await this.applyVoiceSelfAudioStateToEngineAndServer();
  }

  private async applyVoiceSelfAudioStateToEngineAndServer(admission: boolean = false): Promise<void> {
    const revision: number = ++this.voiceAudioRevision;
    const epoch: number = this.sessionEpoch;
    const generation: number = this.meetingEngine.getRoomGeneration();
    const current = (): boolean => epoch === this.sessionEpoch && revision === this.voiceAudioRevision &&
      generation === this.meetingEngine.getRoomGeneration() &&
      this.snapshot.voiceConnected && this.isMatchingActiveVoiceEngineRoom(this.meetingEngine.getState());
    const enable: boolean = !this.snapshot.voiceAudioState.selfMuted &&
      !this.snapshot.voiceAudioState.selfDeafened && (!this.snapshot.pushToTalkMode || this.pttPressed);
    if (!current()) {
      this.emitSnapshot();
      const state: MeetingUiState = this.meetingEngine.getState();
      if (!enable && state.reconnecting && this.isMatchingActiveVoiceEngineRoom(state)) {
        await this.meetingEngine.setMicrophoneEnabled(false);
      }
      return;
    }
    this.meetingEngine.setAudioOutputDeafened(this.snapshot.voiceAudioState.selfDeafened);
    if (admission && !enable) return;
    let granted: boolean = true;
    if (enable && !this.meetingEngine.getState().micEnabled) {
      granted = await this.ensureMediaPermissions(true, false);
      if (!current()) return;
    }

    const outcome = admission && granted ? await this.meetingEngine.startMicrophoneAfterAdmission() :
      await this.meetingEngine.setMicrophoneEnabled(enable && granted);
    if (!current()) return;
    const on: boolean = this.meetingEngine.getState().micEnabled;
    this.snapshot.pttTransmitting = this.pttPressed && on;
    if (enable && (!granted || !outcome.allowed || !on)) {
      this.pttPressed = false;
      this.snapshot.pttTransmitting = false;
      this.snapshot.voiceAudioState.selfMuted = true;
      // A transient focus loss can leave the core waiting to restore a failed
      // press. Revoke it when this channel has fallen back to listen-only.
      if (granted && !on) {
        await this.meetingEngine.setMicrophoneEnabled(false);
        if (!current()) return;
      }
      const denied: string = admission ? ChannelStrings.tr('ch_voice_mic_perm_listen_only', this.langCode) :
        AppStrings.get('media_mic_permission_required');
      this.hostCallbacks.onShowToast(!granted ? denied :
        (outcome.reasonMessage || AppStrings.get('media_mic_publish_failed')));
    }
    await this.syncLocalMediaStateToGuildServer();
  }

  public async toggleVoiceScreenShare(): Promise<void> {
    if (!this.snapshot.voiceConnected) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    const outcome = await this.meetingEngine.toggleScreenShare(true, createDefaultScreenShareOptions());
    if (epoch !== this.sessionEpoch || !this.snapshot.voiceConnected) {
      return;
    }
    const sharingNow: boolean = this.meetingEngine.getState().screenShareEnabled;
    this.snapshot.screenSharingLocal = sharingNow;
    if (!outcome.allowed && outcome.reasonMessage.length > 0) {
      this.hostCallbacks.onShowToast(outcome.reasonMessage);
    }
    await this.syncLocalMediaStateToGuildServer();
  }

  public async toggleVoiceCamera(): Promise<void> {
    if (!this.snapshot.voiceConnected) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    const currentlyOn: boolean = this.meetingEngine.getState().cameraEnabled;
    if (!currentlyOn) {
      const granted: boolean = await this.ensureMediaPermissions(false, true);
      if (epoch !== this.sessionEpoch || !this.snapshot.voiceConnected) {
        return;
      }
      if (!granted) {
        this.hostCallbacks.onShowToast(AppStrings.get('media_camera_permission_required'));
        return;
      }
    }
    const outcome = await this.meetingEngine.toggleCamera(true, currentlyOn);
    if (epoch !== this.sessionEpoch || !this.snapshot.voiceConnected) {
      return;
    }
    this.snapshot.cameraOnLocal = this.meetingEngine.getState().cameraEnabled;
    if (!outcome.allowed && outcome.reasonMessage.length > 0) {
      this.hostCallbacks.onShowToast(outcome.reasonMessage);
    }
    await this.syncLocalMediaStateToGuildServer();
  }

  public async disableVoiceCameraIfActive(): Promise<void> {
    if (!this.snapshot.voiceConnected || !this.meetingEngine.getState().cameraEnabled) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    await this.meetingEngine.toggleCamera(true, true);
    if (epoch !== this.sessionEpoch || !this.snapshot.voiceConnected) {
      return;
    }
    this.snapshot.cameraOnLocal = this.meetingEngine.getState().cameraEnabled;
    await this.syncLocalMediaStateToGuildServer();
  }

  public toggleVoiceLocalRecording(): void {
    if (!this.snapshot.voiceConnected) {
      return;
    }
    this.meetingEngine.toggleLocalRecording();
    const recPhase: RecordingPhase = this.meetingEngine.getState().recordingStatus.phase;
    this.snapshot.recordingActive =
      recPhase === RecordingPhase.RECORDING || recPhase === RecordingPhase.PAUSED;
    this.emitSnapshot();
  }

  public cycleAudioRoute(): void {
    const routeCtrl = this.meetingEngine.getAudioRouteController();
    const routes: Array<AudioRouteEndpoint> = routeCtrl.listAvailableRoutes().filter((route: AudioRouteEndpoint): boolean =>
      route.kind === AudioRouteKind.SYSTEM_DEFAULT || route.kind === AudioRouteKind.SPEAKER ||
      route.kind === AudioRouteKind.EARPIECE);
    if (routes.length === 0) return;
    const current: AudioRouteKind = routeCtrl.getRequestedDefaultRoute();
    const index = routes.findIndex((route: AudioRouteEndpoint): boolean => route.kind === current);
    routeCtrl.selectRoute(routes[(index + 1) % routes.length].kind);
    this.syncAudioRouteLabel();
    this.emitSnapshot();
  }

  private readonly audioRouteListener = (): void => {
    if (!this.snapshot.voiceConnected) return;
    this.syncAudioRouteLabel();
    this.emitSnapshot();
  };

  private syncAudioRouteLabel(): void {
    const kind: AudioRouteKind = this.meetingEngine.getAudioRouteController().getActiveRoute();
    if (kind === AudioRouteKind.BLUETOOTH) {
      this.snapshot.activeAudioRouteLabel = 'BT';
    } else if (kind === AudioRouteKind.WIRED_HEADSET) {
      this.snapshot.activeAudioRouteLabel = 'Wired';
    } else if (kind === AudioRouteKind.EARPIECE) {
      this.snapshot.activeAudioRouteLabel = 'Earpiece';
    } else if (kind === AudioRouteKind.USB_AUDIO) {
      this.snapshot.activeAudioRouteLabel = 'USB';
    } else if (kind === AudioRouteKind.NEARLINK) {
      this.snapshot.activeAudioRouteLabel = 'NearLink';
    } else if (kind === AudioRouteKind.SYSTEM_DEFAULT) {
      this.snapshot.activeAudioRouteLabel = AppStrings.get('media_route_system_default');
    } else {
      this.snapshot.activeAudioRouteLabel = 'Speaker';
    }
  }

  public toggleAiDenoise(): void {
    this.snapshot.aiDenoiseActive = !this.snapshot.aiDenoiseActive;
    this.applyAiDenoiseToEngine(this.snapshot.aiDenoiseActive);
    this.emitSnapshot();
  }

  private applyAiDenoiseToEngine(enabled: boolean): void {
    try {
      this.meetingEngine.ensureMediaEffectsRuntimeBound();
      const fx: MediaEffectsController = this.meetingEngine.getMediaEffectsController();
      fx.setAudioDenoiseMode(enabled ? AudioDenoiseModeUi.GTCRN : AudioDenoiseModeUi.OFF);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'applyAiDenoiseToEngine', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  public toggleStatusFloat(): void {
    this.snapshot.statusFloatVisible = !this.snapshot.statusFloatVisible;
    this.emitSnapshot();
  }

  public setLinkDetailsOpen(open: boolean): void {
    this.snapshot.linkDetailsOpen = open;
    this.emitSnapshot();
  }

  private async syncLocalMediaStateToGuildServer(): Promise<void> {
    const state: MeetingUiState = this.meetingEngine.getState();
    if (!this.snapshot.voiceConnected || !this.isMatchingActiveVoiceEngineRoom(state)) return;
    const muted: boolean = !state.micEnabled;
    const deafened: boolean = this.snapshot.voiceAudioState.selfDeafened;
    const sharing: boolean = this.snapshot.screenSharingLocal;
    const camera: boolean = this.snapshot.cameraOnLocal;
    this.updateLocalVoiceMemberFlagsOptimistic(muted, deafened, sharing, camera);
    this.refreshVoiceStageProjection();
    this.refreshActiveGuildProjections();
    this.emitSnapshot();

    const flags: string = `${muted}:${deafened}:${sharing}:${camera}`;
    if (flags === this.lastVoiceFlags) return;
    this.lastVoiceFlags = flags;
    this.hostCallbacks.onSyncContinuousVoiceTask(
      true, this.snapshot.activeVoiceGuildName, this.snapshot.activeVoiceChannelName,
      this.snapshot.hasActiveStageVideoOrShare, muted
    );

    const generation: number = this.meetingEngine.getRoomGeneration();
    const revision: number = ++this.voiceWriteRevision;
    const guildId: string = this.snapshot.activeVoiceGuildId;
    const channelId: string = this.snapshot.activeVoiceChannelId;
    const title: string = sharing ? this.snapshot.activeVoiceChannelName : '';
    // Preserve server write order across fast press/release transitions, skipping
    // states superseded before dispatch. A new room has an independent queue.
    const current = (): boolean => this.snapshot.voiceConnected && generation === this.meetingEngine.getRoomGeneration() &&
      this.voiceWriteRevision === revision && this.snapshot.activeVoiceChannelId === channelId;
    this.voiceStateWrite = this.voiceStateWrite.then(async (): Promise<void> => {
      if (!current()) return;
      const res = await this.httpClient.updateGuildVoiceState(
        guildId, channelId, muted, deafened, sharing, title, camera
      );
      if (!res.ok && current()) this.lastVoiceFlags = '';
    }).catch((err: Object): void => {
      if (current()) this.lastVoiceFlags = '';
      CohavoraLogger.debug(LOG_TAG, 'updateGuildVoiceState', CohavoraLogger.formatSafeError(err));
    });
    await this.voiceStateWrite;
  }

  private handleMeetingEngineState(mState: MeetingUiState, terminal: boolean = false): void {
    if (!this.isMatchingActiveVoiceEngineRoom(mState)) {
      // Moderation can retire the engine directly, emitting only an empty state
      // in the next generation. A normal join also emits an empty state first.
      if (this.voiceRoomGeneration !== 0 && this.voiceRoomGeneration !== this.meetingEngine.getRoomGeneration() &&
        mState.meetingId.length === 0 && this.meetingEngine.getState().meetingId.length === 0) {
        this.handleVoiceRoomEnded();
      }
      return;
    }
    const prevMic: boolean = this.latestEngineState.micEnabled;
    this.latestEngineState = mState;
    if (terminal || (!mState.connected && !mState.reconnecting && this.snapshot.voiceConnected)) {
      this.handleVoiceRoomEnded();
      return;
    }
    if (!mState.connected) {
      if (mState.reconnecting && this.snapshot.voiceConnected) {
        this.snapshot.voiceConnected = false;
        this.snapshot.voiceConnecting = true;
        this.snapshot.voiceRoomHandle = 0;
        this.lastVoiceFlags = '';
        this.voiceAudioRevision += 1;
        this.voiceWriteRevision += 1;
        if (this.snapshot.pushToTalkMode) {
          this.pttPressed = false;
          this.snapshot.pttTransmitting = false;
          this.meetingEngine.setMicrophoneEnabled(false).catch((err: Object): void => {
            CohavoraLogger.warn(LOG_TAG, 'reconnectMic', err);
          });
          this.hostCallbacks.onSyncContinuousVoiceTask(
            true, this.snapshot.activeVoiceGuildName, this.snapshot.activeVoiceChannelName, false, true
          );
        }
        this.refreshVoiceStageProjection();
        this.emitSnapshot();
      }
      return;
    }
    // CONNECTED may be delivered before the join promise settles.
    if (this.voiceRoomGeneration === 0) this.voiceRoomGeneration = this.meetingEngine.getRoomGeneration();
    const justConnected: boolean = !this.snapshot.voiceConnected;
    const admission: boolean = justConnected && this.pendingVoiceJoinChannelId === this.snapshot.activeVoiceChannelId &&
      this.pendingVoiceJoinGuildId === this.snapshot.activeVoiceGuildId;
    if (justConnected) {
      if (admission || this.pendingVoiceJoinChannelId.length === 0) this.clearVoiceJoin();
      this.snapshot.voiceConnected = true;
    }
    this.snapshot.pttTransmitting = this.pttPressed && mState.micEnabled;
    if (admission) {
      this.applyVoiceSelfAudioStateToEngineAndServer(true).catch((err: Object): void => {
        CohavoraLogger.warn(LOG_TAG, 'voiceAdmissionMic', err);
      });
    } else if (!this.snapshot.pushToTalkMode && !this.snapshot.voiceAudioState.selfDeafened &&
      (justConnected || prevMic !== mState.micEnabled)) {
      this.snapshot.voiceAudioState.selfMuted = !mState.micEnabled;
    }
    const prevShare: boolean = this.snapshot.screenSharingLocal;
    const prevCam: boolean = this.snapshot.cameraOnLocal;
    this.snapshot.voiceRoomHandle = this.meetingEngine.getRoomHandle();
    this.snapshot.screenSharingLocal = mState.screenShareEnabled;
    this.snapshot.cameraOnLocal = mState.cameraEnabled;
    if (
      ((!prevShare && mState.screenShareEnabled) || (!prevCam && mState.cameraEnabled)) &&
      this.stageSelectedFocusUserId.length === 0 &&
      this.sessionUserId.length > 0
    ) {
      this.stageSelectedFocusUserId = this.sessionUserId;
    } else if (
      this.stageSelectedFocusUserId === this.sessionUserId &&
      !mState.screenShareEnabled &&
      !mState.cameraEnabled
    ) {
      this.stageSelectedFocusUserId = '';
    }
    this.snapshot.recordingActive =
      mState.recordingStatus.phase === RecordingPhase.RECORDING ||
      mState.recordingStatus.phase === RecordingPhase.PAUSED;
    this.syncAudioRouteLabel();
    this.refreshVoiceStageProjection();
    this.emitSnapshot();
    if (justConnected || prevMic !== mState.micEnabled ||
      prevShare !== mState.screenShareEnabled || prevCam !== mState.cameraEnabled) {
      this.syncLocalMediaStateToGuildServer().catch((err: Object) => {
        CohavoraLogger.debug(LOG_TAG, 'engineState.syncVoiceState', CohavoraLogger.formatSafeError(err));
      });
    }
  }

  // --- Fig 1 Text Channel, Voice Side-Chat & 1v1 DM Messaging ---

  private normalizeChannelMessageForSelf(raw: ChannelMessage): ChannelMessage {
    const copy: ChannelMessage = copyChannelMessage(raw);
    copy.reactions = normalizeReactionsForUser(copy.reactions, this.sessionUserId);
    copy.senderAvatarUrl = this.resolveMediaUrl(copy.senderAvatarUrl ?? '');
    copy.imageUrl = this.resolveMediaUrl(copy.imageUrl ?? '');
    return copy;
  }

  private normalizeChannelMessageListForSelf(list: Array<ChannelMessage>): Array<ChannelMessage> {
    const out: Array<ChannelMessage> = [];
    for (let i: number = 0; i < list.length; i++) {
      out.push(this.normalizeChannelMessageForSelf(list[i]));
    }
    return out;
  }

  private normalizeDmMessageForSelf(raw: DmMessage): DmMessage {
    const copy: DmMessage = copyDmMessage(raw);
    copy.reactions = normalizeReactionsForUser(copy.reactions, this.sessionUserId);
    copy.senderAvatarUrl = this.resolveMediaUrl(copy.senderAvatarUrl ?? '');
    copy.imageUrl = this.resolveMediaUrl(copy.imageUrl ?? '');
    return copy;
  }

  private normalizeDmMessageListForSelf(list: Array<DmMessage>): Array<DmMessage> {
    const out: Array<DmMessage> = [];
    for (let i: number = 0; i < list.length; i++) {
      out.push(this.normalizeDmMessageForSelf(list[i]));
    }
    return out;
  }

  private normalizeGuildMemberMedia(raw: GuildMember): GuildMember {
    const copy: GuildMember = copyGuildMember(raw);
    copy.avatarUrl = this.resolveMediaUrl(copy.avatarUrl ?? '');
    return copy;
  }

  private normalizeGuildMemberListMedia(list: Array<GuildMember>): Array<GuildMember> {
    const out: Array<GuildMember> = [];
    for (let i: number = 0; i < list.length; i++) {
      out.push(this.normalizeGuildMemberMedia(list[i]));
    }
    return out;
  }

  private normalizeGuildBanMedia(raw: GuildBan): GuildBan {
    return {
      guildId: raw.guildId,
      userId: raw.userId,
      account: raw.account,
      nickname: raw.nickname,
      avatarUrl: this.resolveMediaUrl(raw.avatarUrl ?? ''),
      operatorUserId: raw.operatorUserId,
      operatorNickname: raw.operatorNickname,
      reason: raw.reason,
      createdAtMs: raw.createdAtMs
    };
  }

  private isViewingTextChannel(guildId: string, channelId: string): boolean {
    return !this.historyDetached && !this.snapshot.friendsRailSelected &&
      this.snapshot.centerPaneMode === 'text_channel' && this.snapshot.textOverlayMode === 'none' &&
      this.snapshot.selectedGuild?.guildId === guildId && this.snapshot.selectedTextChannel?.channelId === channelId;
  }

  private updateHistoryOverlay(channelId: string, merged: Array<ChannelMessage>): void {
    if (this.overlayMessages.length === 0 || this.snapshot.selectedTextChannel?.channelId !== channelId) return;
    const byId: Map<string, ChannelMessage> = new Map<string, ChannelMessage>();
    for (let i: number = 0; i < merged.length; i++) {
      byId.set(merged[i].messageId, merged[i]);
    }
    let changed: boolean = false;
    for (let i: number = 0; i < this.overlayMessages.length; i++) {
      const old: ChannelMessage = this.overlayMessages[i];
      const fresh: ChannelMessage | undefined = byId.get(old.messageId);
      if (old.channelId === channelId && fresh !== undefined) {
        this.overlayMessages[i] = copyChannelMessage(fresh);
        changed = true;
      }
    }
    if (changed) this.refreshOverlayMessagesModel();
  }

  private resolveCachedReactionMe(
    channelId: string,
    messageId: string,
    emoji: string,
    fallbackMe: boolean
  ): boolean {
    const cachedList: Array<ChannelMessage> | undefined = this.messagesByChannel.get(channelId);
    if (cachedList !== undefined) {
      for (let i: number = 0; i < cachedList.length; i++) {
        if (cachedList[i].messageId === messageId) {
          const reactions: Array<MessageReaction> = cachedList[i].reactions;
          for (let j: number = 0; j < reactions.length; j++) {
            if (reactions[j].emoji === emoji) {
              return isReactionActiveForUser(reactions[j], this.sessionUserId);
            }
          }
          return false;
        }
      }
    }
    for (let i: number = 0; i < this.overlayMessages.length; i++) {
      if (this.overlayMessages[i].messageId === messageId) {
        const reactions: Array<MessageReaction> = this.overlayMessages[i].reactions;
        for (let j: number = 0; j < reactions.length; j++) {
          if (reactions[j].emoji === emoji) {
            return isReactionActiveForUser(reactions[j], this.sessionUserId);
          }
        }
        return false;
      }
    }
    return fallbackMe;
  }

  private async loadChannelHistoryAsync(
    guildId: string,
    channelId: string,
    isVoiceSideChat: boolean = false,
    password: string = ''
  ): Promise<void> {
    if (this.historyDetached || this.findChannel(guildId, channelId) === null) return;
    const request: MessageHistoryRequest = this.channelHistory.begin(channelId);
    try {
      const res = await this.httpClient.listChannelMessages(guildId, channelId, 0, 60, false, password);
      if (!this.channelHistory.owns(request) || !res.ok || res.data === null ||
        this.findChannel(guildId, channelId) === null) return;
      const page: ChannelMessagePage = res.data;
      if (page.guildId !== guildId || page.channelId !== channelId ||
        page.messages.some((m: ChannelMessage): boolean => m.guildId !== guildId || m.channelId !== channelId)) return;
      const merged: Array<ChannelMessage> | null = this.channelHistory.merge(
        request, this.messagesByChannel.get(channelId) ?? [],
        this.normalizeChannelMessageListForSelf(page.messages), page.hasMore
      );
      if (merged === null) return;
      this.putChannelMessagesBounded(channelId, merged);
      if (!isVoiceSideChat && this.isViewingTextChannel(guildId, channelId) && merged.length > 0) {
        this.markChannelReadOptimistic(guildId, channelId, merged[merged.length - 1].seq);
        this.refreshRailModel();
        this.refreshChannelTreeModel();
      }
      if (this.snapshot.activeVoiceChannelId === channelId) {
        this.refreshVoiceSideChatModel();
      }
      if (this.snapshot.selectedTextChannel?.channelId === channelId) {
        this.updateHistoryOverlay(channelId, merged);
        this.refreshTextChannelMessagesModel();
      }
      this.emitSnapshot();
    } finally {
      this.channelHistory.finish(request);
    }
  }

  private async loadGuildMembersAsync(guildId: string): Promise<void> {
    const revision: number = this.directoryRevision;
    const res = await this.httpClient.listGuildMembers(guildId);
    if (revision !== this.directoryRevision || this.findGuild(guildId) === null || !res.ok || res.data === null) {
      return;
    }
    this.membersByGuild.set(guildId, this.normalizeGuildMemberListMedia(res.data));
    if (this.snapshot.selectedGuild !== null && this.snapshot.selectedGuild.guildId === guildId) {
      this.refreshMemberRosterModel();
      this.emitSnapshot();
    }
  }

  private isAsciiEmailLocalChar(ch: string): boolean {
    if (ch.length === 0) {
      return false;
    }
    const code: number = ch.charCodeAt(0);
    return (
      (code >= 48 && code <= 57) ||
      (code >= 65 && code <= 90) ||
      (code >= 97 && code <= 122) ||
      ch === '.' ||
      ch === '_' ||
      ch === '+' ||
      ch === '-'
    );
  }

  private isMentionTrailingBoundary(ch: string): boolean {
    if (ch.length === 0) {
      return true;
    }
    if (/\s/.test(ch)) {
      return true;
    }
    return '.,!?;:()[]{}<>"\'`~@#$%^&*+=|\\/-，。！？、；：（）【】《》「」『』“”‘’·…—'.indexOf(ch) >= 0;
  }

  private extractMentionUserIds(guildId: string, content: string): Array<string> {
    if (content.indexOf('@') < 0) {
      return [];
    }
    const candidates: Array<MentionCandidate> = [];
    const seenMemberIds: Set<string> = new Set<string>();
    const roster: Array<GuildMember> = this.membersByGuild.get(guildId) ?? [];
    for (let i: number = 0; i < roster.length; i++) {
      const m: GuildMember = roster[i];
      const uid: string = m.userId.trim();
      const nick: string = m.nickname.trim();
      if (uid.length > 0 && nick.length > 0 && !seenMemberIds.has(uid)) {
        seenMemberIds.add(uid);
        candidates.push({
          userId: uid,
          nickname: nick,
          lowerNickname: nick.toLowerCase()
        });
      }
    }
    const g: GuildSnapshot | null = this.findGuild(guildId);
    if (g !== null) {
      for (let i: number = 0; i < g.voiceStates.length; i++) {
        const vs: VoiceMemberState = g.voiceStates[i];
        const uid: string = vs.userId.trim();
        const nick: string = vs.nickname.trim();
        if (uid.length > 0 && nick.length > 0 && !seenMemberIds.has(uid)) {
          seenMemberIds.add(uid);
          candidates.push({
            userId: uid,
            nickname: nick,
            lowerNickname: nick.toLowerCase()
          });
        }
      }
    }
    if (candidates.length === 0) {
      return [];
    }
    candidates.sort((a: MentionCandidate, b: MentionCandidate): number => {
      if (b.nickname.length !== a.nickname.length) {
        return b.nickname.length - a.nickname.length;
      }
      return a.userId.localeCompare(b.userId);
    });

    const lowerContent: string = content.toLowerCase();
    const mentions: Array<string> = [];
    const seenMentions: Set<string> = new Set<string>();
    let idx: number = 0;
    while (idx < content.length) {
      const atIdx: number = content.indexOf('@', idx);
      if (atIdx < 0) {
        break;
      }
      if (atIdx > 0 && this.isAsciiEmailLocalChar(content.charAt(atIdx - 1))) {
        idx = atIdx + 1;
        continue;
      }
      let matchedEnd: number = -1;
      for (let cIdx: number = 0; cIdx < candidates.length; cIdx++) {
        const cand: MentionCandidate = candidates[cIdx];
        const startIdx: number = atIdx + 1;
        const endIdx: number = startIdx + cand.nickname.length;
        if (endIdx > content.length) {
          continue;
        }
        if (lowerContent.substring(startIdx, endIdx) !== cand.lowerNickname) {
          continue;
        }
        if (endIdx < content.length && !this.isMentionTrailingBoundary(content.charAt(endIdx))) {
          continue;
        }
        if (!seenMentions.has(cand.userId)) {
          seenMentions.add(cand.userId);
          mentions.push(cand.userId);
        }
        matchedEnd = endIdx;
        break;
      }
      idx = matchedEnd > atIdx ? matchedEnd : atIdx + 1;
    }
    return mentions;
  }

  public setReplyDraft(draft: ReplyDraftTarget | null): void {
    this.snapshot.replyDraft = draft;
    this.emitSnapshot();
  }

  public async sendActiveTextChannelMessage(
    content: string,
    imageUrl: string = '',
    imageWidth: number = 0,
    imageHeight: number = 0,
    password: string = ''
  ): Promise<void> {
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    const ch: GuildChannel | null = this.snapshot.selectedTextChannel;
    const trimmed: string = content.trim();
    const cleanImageUrl: string = imageUrl.trim();
    if (g === null || ch === null || (trimmed.length === 0 && cleanImageUrl.length === 0)) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    const replyId: string = this.snapshot.replyDraft !== null ? this.snapshot.replyDraft.messageId : '';
    const mentions: Array<string> = this.extractMentionUserIds(g.guildId, trimmed);
    this.snapshot.replyDraft = null;
    this.emitSnapshot();

    const msgKind: string = cleanImageUrl.length > 0 ? 'image' : 'text';
    const res = await this.httpClient.sendChannelMessage(
      g.guildId,
      ch.channelId,
      trimmed,
      msgKind,
      replyId,
      '',
      mentions,
      password,
      cleanImageUrl,
      imageWidth,
      imageHeight
    );
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok && res.data !== null) {
      this.ingestChannelMessage(res.data);
    } else if (!res.ok) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
  }

  public async sendVoiceSideChatMessage(
    content: string,
    imageUrl: string = '',
    imageWidth: number = 0,
    imageHeight: number = 0,
    password: string = ''
  ): Promise<void> {
    const gId: string = this.snapshot.activeVoiceGuildId;
    const cId: string = this.snapshot.activeVoiceChannelId;
    const trimmed: string = content.trim();
    const cleanImageUrl: string = imageUrl.trim();
    if (gId.length === 0 || cId.length === 0 || (trimmed.length === 0 && cleanImageUrl.length === 0)) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    const mentions: Array<string> = this.extractMentionUserIds(gId, trimmed);
    const msgKind: string = cleanImageUrl.length > 0 ? 'image' : 'text';
    const res = await this.httpClient.sendChannelMessage(
      gId,
      cId,
      trimmed,
      msgKind,
      '',
      '',
      mentions,
      password,
      cleanImageUrl,
      imageWidth,
      imageHeight
    );
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok && res.data !== null) {
      this.ingestChannelMessage(res.data);
    } else if (!res.ok) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
  }

  public async postVoiceInviteToTextChannel(): Promise<void> {
    const vGuildId: string = this.snapshot.activeVoiceGuildId;
    const vChanId: string = this.snapshot.activeVoiceChannelId;
    if (vGuildId.length === 0 || vChanId.length === 0) {
      return;
    }
    let targetTextChannelId: string = '';
    if (
      this.snapshot.selectedGuild !== null &&
      this.snapshot.selectedGuild.guildId === vGuildId &&
      this.snapshot.selectedTextChannel !== null
    ) {
      targetTextChannelId = this.snapshot.selectedTextChannel.channelId;
    } else if (this.snapshot.lastTextChannelId.length > 0) {
      targetTextChannelId = this.snapshot.lastTextChannelId;
    } else {
      const g: GuildSnapshot | null = this.findGuild(vGuildId);
      if (g !== null) {
        for (let i: number = 0; i < g.channels.length; i++) {
          if (g.channels[i].kind === 'text') {
            targetTextChannelId = g.channels[i].channelId;
            break;
          }
        }
      }
    }
    if (targetTextChannelId.length === 0) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    const inviteText: string = `${this.snapshot.activeVoiceChannelName}`;
    const res = await this.httpClient.sendChannelMessage(
      vGuildId,
      targetTextChannelId,
      inviteText,
      'voice_invite',
      '',
      vChanId
    );
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok && res.data !== null) {
      this.ingestChannelMessage(res.data);
      this.hostCallbacks.onShowToast(ChannelStrings.tr('ch_msg_voice_invite_title', this.langCode));
    }
  }

  public async toggleMessageReaction(
    channelId: string,
    messageId: string,
    emoji: string,
    currentlyMe: boolean,
    password: string = ''
  ): Promise<void> {
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    if (g === null) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    const effectiveMe: boolean = this.resolveCachedReactionMe(
      channelId,
      messageId,
      emoji,
      currentlyMe
    );
    const res = await this.httpClient.reactChannelMessage(
      g.guildId,
      channelId,
      messageId,
      emoji,
      !effectiveMe,
      password
    );
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok && res.data !== null) {
      this.ingestChannelMessage(res.data);
    }
  }

  public async toggleMessagePin(channelId: string, messageId: string, nextPinned: boolean): Promise<void> {
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    if (g === null) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    const res = await this.httpClient.pinChannelMessage(g.guildId, channelId, messageId, nextPinned);
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok && res.data !== null) {
      this.ingestChannelMessage(res.data);
      if (this.snapshot.textOverlayMode === 'pins' && this.snapshot.selectedGuild?.guildId === g.guildId &&
        this.snapshot.selectedTextChannel?.channelId === channelId) {
        await this.openPinnedMessagesOverlay();
      }
    }
  }

  public async deleteChannelMessage(channelId: string, messageId: string): Promise<void> {
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    if (g === null) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    const res = await this.httpClient.deleteChannelMessage(g.guildId, channelId, messageId);
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok) {
      this.markMessageDeletedInCache(channelId, messageId, g.guildId, 0);
    }
  }

  private noteChannelMessageChange(channelId: string, messageId: string): void {
    this.channelHistory.noteChange(channelId, messageId);
    if (this.snapshot.textOverlayLoading && this.snapshot.selectedTextChannel?.channelId === channelId) {
      this.changedOverlayIds.add(messageId);
    }
  }

  private resetTextOverlay(): void {
    this.overlayRevision++;
    this.changedOverlayIds.clear();
    this.snapshot.textOverlayMode = 'none';
    this.snapshot.textOverlayLoading = false;
    this.snapshot.textSearchKeyword = '';
    this.overlayMessages = [];
    this.refreshOverlayMessagesModel();
  }

  public async openPinnedMessagesOverlay(password: string = ''): Promise<void> {
    await this.loadTextOverlay('pins', '', password);
  }

  public openChannelSearchOverlay(): void {
    this.resetTextOverlay();
    this.snapshot.textOverlayMode = 'search';
    this.emitSnapshot();
  }

  public closeTextOverlay(): void {
    const wasOpen: boolean = this.snapshot.textOverlayMode !== 'none';
    this.resetTextOverlay();
    const guild: GuildSnapshot | null = this.snapshot.selectedGuild;
    const channel: GuildChannel | null = this.snapshot.selectedTextChannel;
    if (wasOpen && guild !== null && channel !== null && this.isViewingTextChannel(guild.guildId, channel.channelId)) {
      // Overlay rows may be older, newer, or filtered. Only the restored timeline is now visible.
      let maxSeq: number = 0;
      const messages: Array<ChannelMessage> = this.messagesByChannel.get(channel.channelId) ?? [];
      for (let i: number = 0; i < messages.length; i++) {
        const msg: ChannelMessage = messages[i];
        if (!msg.deleted && msg.guildId === guild.guildId && msg.channelId === channel.channelId) {
          maxSeq = Math.max(maxSeq, msg.seq);
        }
      }
      if (maxSeq > 0) this.markChannelReadOptimistic(guild.guildId, channel.channelId, maxSeq);
      this.refreshTextChannelMessagesModel();
      this.refreshRailModel();
      this.refreshChannelTreeModel();
    }
    this.emitSnapshot();
  }

  public async runChannelMessageSearch(keyword: string, password: string = ''): Promise<void> {
    if (this.snapshot.textOverlayMode !== 'search') return;
    await this.loadTextOverlay('search', keyword, password);
  }

  private async loadTextOverlay(mode: 'pins' | 'search', keyword: string, password: string): Promise<void> {
    const guild: GuildSnapshot | null = this.snapshot.selectedGuild;
    const channel: GuildChannel | null = this.snapshot.selectedTextChannel;
    if (guild === null || channel === null || this.historyDetached || this.snapshot.friendsRailSelected ||
      this.snapshot.centerPaneMode !== 'text_channel') return;
    this.resetTextOverlay();
    const revision: number = this.overlayRevision;
    const current = (): boolean => revision === this.overlayRevision && !this.historyDetached &&
      !this.snapshot.friendsRailSelected && this.snapshot.centerPaneMode === 'text_channel' &&
      this.snapshot.selectedGuild?.guildId === guild.guildId &&
      this.snapshot.selectedTextChannel?.channelId === channel.channelId &&
      this.snapshot.textOverlayMode === mode && this.snapshot.textSearchKeyword === keyword;
    this.snapshot.textOverlayMode = mode;
    this.snapshot.textSearchKeyword = keyword;
    const clean: string = keyword.trim();
    this.snapshot.textOverlayLoading = mode === 'pins' || clean.length > 0;
    this.emitSnapshot();
    if (!current() || !this.snapshot.textOverlayLoading) return;
    try {
      let rows: Array<ChannelMessage> = [];
      if (mode === 'pins') {
        const res = await this.httpClient.listChannelMessages(guild.guildId, channel.channelId, 0, 50, true, password);
        if (res.ok && res.data !== null && res.data.guildId === guild.guildId &&
          res.data.channelId === channel.channelId) rows = res.data.messages;
      } else {
        const res = await this.httpClient.searchChannelMessages(guild.guildId, channel.channelId, clean, 40, password);
        if (res.ok && res.data !== null) rows = res.data;
      }
      if (!current() || rows.some((m: ChannelMessage): boolean =>
        m.guildId !== guild.guildId || m.channelId !== channel.channelId)) return;
      // Only the server can decide if edited text still matches a search or pin filter.
      // Omit changed rows from this older result, even if they never existed in the timeline.
      const valid: Array<ChannelMessage> = rows.filter((row: ChannelMessage): boolean =>
        !row.deleted && !this.changedOverlayIds.has(row.messageId));
      this.overlayMessages = this.normalizeChannelMessageListForSelf(valid);
      this.refreshOverlayMessagesModel();
    } finally {
      if (current()) {
        this.changedOverlayIds.clear();
        this.snapshot.textOverlayLoading = false;
        this.emitSnapshot();
      }
    }
  }

  public toggleMemberRoster(): void {
    this.snapshot.rosterVisible = !this.snapshot.rosterVisible;
    this.emitSnapshot();
  }

  public toggleVoiceSideChat(): void {
    this.snapshot.voiceSideChatVisible = !this.snapshot.voiceSideChatVisible;
    if (this.snapshot.voiceSideChatVisible && this.snapshot.activeVoiceChannelId.length > 0) {
      this.loadChannelHistoryAsync(
        this.snapshot.activeVoiceGuildId,
        this.snapshot.activeVoiceChannelId,
        true
      ).catch(() => {});
    }
    this.emitSnapshot();
  }

  public setVoiceAllMembersOpen(open: boolean): void {
    this.snapshot.voiceAllMembersOpen = open;
    this.emitSnapshot();
  }

  public selectStageFocusMember(userId: string): void {
    const clean: string = userId.trim();
    this.stageSelectedFocusUserId = this.stageSelectedFocusUserId === clean ? '' : clean;
    this.refreshVoiceStageProjection();
    this.emitSnapshot();
  }

  public stopWatchingStageStream(): void {
    if (this.stageSelectedFocusUserId.length === 0) {
      return;
    }
    this.stageSelectedFocusUserId = '';
    this.refreshVoiceStageProjection();
    this.emitSnapshot();
  }

  public async watchLiveMemberStream(guildId: string, channelId: string, userId: string): Promise<void> {
    const cleanUid: string = userId.trim();
    if (cleanUid.length === 0) {
      return;
    }
    await this.joinOrOpenVoiceStage(guildId, channelId, cleanUid);
  }

  // --- Direct Messages & Friend Actions ---

  private isViewingDm(threadId: string): boolean {
    return !this.historyDetached && this.snapshot.friendsRailSelected &&
      this.snapshot.centerPaneMode === 'dm_chat' && this.snapshot.selectedDmThread?.threadId === threadId;
  }

  private markDmRead(threadId: string, readSeq: number): void {
    const selected: DmThread | null = this.snapshot.selectedDmThread;
    if (selected === null || !this.isViewingDm(threadId) || readSeq <= 0) return;
    for (let i: number = 0; i < this.dmThreads.length; i++) {
      const thread: DmThread = this.dmThreads[i];
      if (thread.threadId !== threadId || thread.peerUserId !== selected.peerUserId) continue;
      const previous: number = Math.max(thread.lastReadSeq, selected.lastReadSeq);
      thread.lastReadSeq = Math.max(previous, readSeq);
      if (thread.lastReadSeq >= thread.lastSeq) thread.unreadCount = 0;
      this.snapshot.selectedDmThread = copyDmThread(thread);
      if (readSeq > previous && thread.peerUserId.length > 0) {
        this.httpClient.openDmThread(thread.peerUserId, readSeq).catch(() => {});
      }
      return;
    }
  }

  public async openDmByThread(threadId: string, peerUserId: string): Promise<void> {
    if (this.historyDetached) return;
    this.dmOpenRevision++;
    let target: DmThread | null = null;
    for (let i: number = 0; i < this.dmThreads.length; i++) {
      if (this.dmThreads[i].threadId === threadId) {
        target = copyDmThread(this.dmThreads[i]);
        break;
      }
    }
    if (target === null && peerUserId.length > 0) {
      await this.openDmWithUser(peerUserId);
      return;
    }
    if (target === null) {
      return;
    }
    this.resetTextOverlay();
    this.snapshot.friendsRailSelected = true;
    this.snapshot.selectedDmThread = target;
    this.snapshot.centerPaneMode = 'dm_chat';
    this.snapshot.compactShowSidebar = false;
    this.touchDmMessagesLru(threadId);
    this.refreshRailModel();
    this.refreshFriendsAndDmModels();
    this.refreshDmMessagesModel();
    const pending: Promise<void> = this.loadDmHistoryAsync(threadId);
    this.emitSnapshot();
    await pending;
  }

  private async loadDmHistoryAsync(threadId: string): Promise<void> {
    const request: MessageHistoryRequest = this.dmHistory.begin(threadId);
    try {
      const res = await this.httpClient.listDmHistory(threadId, 0, 60);
      if (!this.dmHistory.owns(request) || !res.ok || res.data === null || res.data.threadId !== threadId ||
        res.data.messages.some((m: DmMessage): boolean => m.threadId !== threadId)) return;
      const merged: Array<DmMessage> | null = this.dmHistory.merge(
        request, this.messagesByDmThread.get(threadId) ?? [],
        this.normalizeDmMessageListForSelf(res.data.messages), res.data.hasMore
      );
      if (merged === null) return;
      this.putDmMessagesBounded(threadId, merged);
      if (!this.isViewingDm(threadId)) return;
      if (merged.length > 0) this.markDmRead(threadId, merged[merged.length - 1].seq);
      this.refreshRailModel();
      this.refreshFriendsAndDmModels();
      this.refreshDmMessagesModel();
      this.emitSnapshot();
    } finally {
      this.dmHistory.finish(request);
    }
  }

  public async openDmWithUser(peerUserId: string): Promise<void> {
    const cleanPeer: string = peerUserId.trim();
    if (this.historyDetached || cleanPeer.length === 0 || cleanPeer === this.sessionUserId) {
      return;
    }
    const revision: number = ++this.dmOpenRevision;
    const openRes = await this.httpClient.openDmThread(cleanPeer);
    if (revision !== this.dmOpenRevision) {
      return;
    }
    if (!openRes.ok || openRes.data === null) {
      this.hostCallbacks.onShowToast(openRes.errMsg);
      return;
    }
    this.upsertDmThread(openRes.data);
    await this.openDmByThread(openRes.data.threadId, cleanPeer);
  }

  public async sendActiveDmMessage(content: string, asVoiceInvite: boolean = false): Promise<void> {
    const thread: DmThread | null = this.snapshot.selectedDmThread;
    if (thread === null) {
      return;
    }
    const trimmed: string = content.trim();
    if (!asVoiceInvite && trimmed.length === 0) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    const inviteG: string = asVoiceInvite ? this.snapshot.activeVoiceGuildId : '';
    const inviteC: string = asVoiceInvite ? this.snapshot.activeVoiceChannelId : '';
    const inviteName: string = asVoiceInvite ? this.snapshot.activeVoiceChannelName : '';
    const msgText: string = asVoiceInvite && trimmed.length === 0 ? inviteName : trimmed;
    const res = await this.httpClient.sendDmMessage(
      thread.threadId,
      thread.peerUserId,
      msgText,
      asVoiceInvite ? 'voice_invite' : 'text',
      '',
      inviteG,
      inviteC,
      inviteName
    );
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok && res.data !== null) {
      this.upsertDmThread(res.data.thread);
      this.ingestDmMessage(res.data.message);
    } else if (!res.ok) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
  }

  public async pullFriendToActiveVoice(peerUserId: string): Promise<void> {
    if (this.snapshot.activeVoiceGuildId.length === 0 || this.snapshot.activeVoiceChannelId.length === 0) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    const res = await this.httpClient.sendDmMessage(
      '',
      peerUserId,
      this.snapshot.activeVoiceChannelName,
      'voice_invite',
      '',
      this.snapshot.activeVoiceGuildId,
      this.snapshot.activeVoiceChannelId,
      this.snapshot.activeVoiceChannelName
    );
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok && res.data !== null) {
      this.upsertDmThread(res.data.thread);
      this.ingestDmMessage(res.data.message);
      this.hostCallbacks.onShowToast(ChannelStrings.tr('ch_msg_voice_invite_title', this.langCode));
      this.refreshFriendsAndDmModels();
      this.emitSnapshot();
    } else if (!res.ok) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
  }

  // --- DND, Channel Options, Member Menu, Template Wizard & Quick Switcher ---

  public copyTextToClipboard(text: string, toastText: string): void {
    const clean: string = text.trim();
    if (clean.length === 0) {
      return;
    }
    try {
      const data: pasteboard.PasteData = pasteboard.createData(pasteboard.MIMETYPE_TEXT_PLAIN, clean);
      pasteboard.getSystemPasteboard().setData(data).catch(() => {});
      this.hostCallbacks.onShowToast(toastText);
    } catch (_err) {
    }
  }

  public openGuildDndAndMenu(guildId: string): void {
    const g: GuildSnapshot | null = this.findGuild(guildId);
    if (g === null) {
      return;
    }
    this.snapshot.dndSheetOpen = true;
    this.snapshot.dndTargetGuildId = g.guildId;
    this.snapshot.dndTargetChannelId = '';
    this.snapshot.dndTargetTitle = g.name;
    this.snapshot.dndCurrentlyMuted = BusinessNativeBridge.guildIsDndMutedAt(g.muteUntilMs, Date.now());
    this.snapshot.dndIsChannelTarget = false;
    this.snapshot.dndChannelFollowed = false;
    this.snapshot.dndCanEditChannel = false;
    this.emitSnapshot();
  }

  public openChannelOptionsMenu(channelId: string, isVoice: boolean): void {
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    if (g === null) {
      return;
    }
    const ch: GuildChannel | null = this.findChannel(g.guildId, channelId);
    if (ch === null) {
      return;
    }
    const isOwner: boolean = g.ownerUserId === this.sessionUserId;
    const canEdit: boolean = hasGuildPermission(
      g.myPermissions,
      isOwner,
      isVoice ? GUILD_PERM_MANAGE_VOICE_CH : GUILD_PERM_MANAGE_TEXT_CH
    );
    this.snapshot.dndSheetOpen = true;
    this.snapshot.dndTargetGuildId = g.guildId;
    this.snapshot.dndTargetChannelId = ch.channelId;
    this.snapshot.dndTargetTitle = isVoice ? ch.name : `# ${ch.name}`;
    this.snapshot.dndCurrentlyMuted = BusinessNativeBridge.guildIsDndMutedAt(ch.muteUntilMs, Date.now());
    this.snapshot.dndIsChannelTarget = true;
    this.snapshot.dndChannelFollowed = ch.followed;
    this.snapshot.dndCanEditChannel = canEdit;
    this.emitSnapshot();
  }

  public closeDndMenu(): void {
    this.snapshot.dndSheetOpen = false;
    this.emitSnapshot();
  }

  public async applyDndDuration(durationMinutes: number): Promise<void> {
    if (!BusinessNativeBridge.guildIsSupportedDndDuration(durationMinutes)) {
      return;
    }
    const gId: string = this.snapshot.dndTargetGuildId;
    const cId: string = this.snapshot.dndTargetChannelId;
    if (gId.length === 0) {
      return;
    }
    const optimisticUntil: number = BusinessNativeBridge.guildComputeDndMuteUntilMs(
      durationMinutes,
      Date.now()
    );
    this.applyMuteUntilLocal(gId, cId, optimisticUntil);
    this.snapshot.dndSheetOpen = false;
    this.refreshRailModel();
    this.refreshChannelTreeModel();
    this.emitSnapshot();

    const epoch: number = this.sessionEpoch;
    const patch: SetGuildPrefPatch = {
      guildId: gId,
      channelId: cId.length > 0 ? cId : undefined,
      muteDurationMinutes: durationMinutes
    };
    const res = await this.httpClient.setGuildPref(patch);
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok && res.data !== null) {
      this.applyMuteUntilLocal(gId, cId, res.data.muteUntilMs);
      this.refreshRailModel();
      this.refreshChannelTreeModel();
      this.emitSnapshot();
    }
  }

  public async toggleTargetChannelFollow(): Promise<void> {
    const gId: string = this.snapshot.dndTargetGuildId;
    const cId: string = this.snapshot.dndTargetChannelId;
    if (gId.length === 0 || cId.length === 0) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    const nextFollowed: boolean = !this.snapshot.dndChannelFollowed;
    this.snapshot.dndSheetOpen = false;
    const res = await this.httpClient.setGuildPref({
      guildId: gId,
      channelId: cId,
      followed: nextFollowed
    });
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok && res.data !== null) {
      const ch: GuildChannel | null = this.findChannel(gId, cId);
      if (ch !== null) {
        ch.followed = res.data.followed;
        this.pendingDirectory?.notePreferences(gId, cId, { followed: ch.followed });
        this.syncSelectedGuildFromMaster(gId);
      }
      this.refreshChannelTreeModel();
      this.emitSnapshot();
    }
  }

  public async toggleSelectedGuildPrivacyPref(
    allowDm?: boolean,
    suppressEveryone?: boolean
  ): Promise<void> {
    const gId: string = this.snapshot.dndTargetGuildId;
    if (gId.length === 0) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    const res = await this.httpClient.setGuildPref({
      guildId: gId,
      allowDirectMessages: allowDm,
      suppressEveryone: suppressEveryone
    });
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok && res.data !== null) {
      const g: GuildSnapshot | null = this.findGuild(gId);
      if (g !== null) {
        g.allowDirectMessages = res.data.allowDirectMessages;
        g.suppressEveryone = res.data.suppressEveryone;
        this.syncSelectedGuildFromMaster(gId);
        this.emitSnapshot();
      }
    }
  }

  public async createAndCopyServerInvite(guildId: string, channelId: string = ''): Promise<void> {
    const epoch: number = this.sessionEpoch;
    const res = await this.httpClient.createGuildInvite(guildId, channelId);
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok && res.data !== null) {
      const code: string = res.data.inviteCode;
      this.copyTextToClipboard(
        code,
        ChannelStrings.fmt('ch_guild_invite_copied', this.langCode, code)
      );
    } else {
      const g: GuildSnapshot | null = this.findGuild(guildId);
      if (g !== null && g.inviteCode.length > 0) {
        this.copyTextToClipboard(
          g.inviteCode,
          ChannelStrings.fmt('ch_guild_invite_copied', this.langCode, g.inviteCode)
        );
      } else if (!res.ok) {
        this.hostCallbacks.onShowToast(res.errMsg);
      }
    }
  }

  public async leaveTargetGuild(guildId: string): Promise<void> {
    const epoch: number = this.sessionEpoch;
    this.snapshot.dndSheetOpen = false;
    if (this.snapshot.activeVoiceGuildId === guildId) {
      await this.leaveActiveVoice(false);
      if (epoch !== this.sessionEpoch) {
        return;
      }
    }
    const res = await this.httpClient.leaveGuild(guildId);
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok) {
      this.removeGuildLocal(guildId);
    } else {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
  }

  // --- Channel Create / Edit / Delete Modal ---

  public openCreateChannelEditor(kind: string): void {
    this.snapshot.dndSheetOpen = false;
    this.snapshot.channelEditorOpen = true;
    this.snapshot.channelEditorIsEdit = false;
    this.snapshot.channelEditorChannelId = '';
    this.snapshot.channelEditorKind = kind === 'voice' ? 'voice' : 'text';
    this.snapshot.channelEditorInitialName = '';
    this.snapshot.channelEditorInitialTopic = '';
    this.snapshot.channelEditorInitialLimit = kind === 'voice' ? 50 : 0;
    this.snapshot.channelEditorInitialBitrate = 96;
    this.snapshot.channelEditorBusy = false;
    this.emitSnapshot();
  }

  public openEditTargetChannelEditor(): void {
    const gId: string = this.snapshot.dndTargetGuildId;
    const cId: string = this.snapshot.dndTargetChannelId;
    const ch: GuildChannel | null = this.findChannel(gId, cId);
    if (ch === null) {
      return;
    }
    this.snapshot.dndSheetOpen = false;
    this.snapshot.channelEditorOpen = true;
    this.snapshot.channelEditorIsEdit = true;
    this.snapshot.channelEditorChannelId = ch.channelId;
    this.snapshot.channelEditorKind = ch.kind;
    this.snapshot.channelEditorInitialName = ch.name;
    this.snapshot.channelEditorInitialTopic = ch.topic;
    this.snapshot.channelEditorInitialLimit = ch.userLimit;
    this.snapshot.channelEditorInitialBitrate = ch.bitrateKbps > 0 ? ch.bitrateKbps : 64;
    this.snapshot.channelEditorBusy = false;
    this.emitSnapshot();
  }

  public closeChannelEditor(): void {
    this.snapshot.channelEditorOpen = false;
    this.emitSnapshot();
  }

  public async submitChannelEditor(
    name: string,
    topic: string,
    userLimit: number,
    bitrateKbps: number,
    password?: string,
    exposeVoicePresence?: boolean
  ): Promise<void> {
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    const cleanName: string = name.trim();
    if (g === null || cleanName.length === 0 || this.snapshot.channelEditorBusy) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    this.snapshot.channelEditorBusy = true;
    this.emitSnapshot();

    if (this.snapshot.channelEditorIsEdit) {
      const res = await this.httpClient.updateGuildChannel(
        g.guildId,
        this.snapshot.channelEditorChannelId,
        cleanName,
        topic.trim(),
        this.snapshot.channelEditorKind === 'voice' ? userLimit : undefined,
        this.snapshot.channelEditorKind === 'voice' ? bitrateKbps : undefined,
        undefined,
        password,
        this.snapshot.channelEditorKind === 'voice' ? exposeVoicePresence : undefined
      );
      if (epoch !== this.sessionEpoch) {
        return;
      }
      this.snapshot.channelEditorBusy = false;
      if (res.ok && res.data !== null) {
        this.snapshot.channelEditorOpen = false;
        this.upsertChannelInGuild(g.guildId, res.data);
      } else if (!res.ok) {
        this.hostCallbacks.onShowToast(res.errMsg);
      }
    } else {
      const res = await this.httpClient.createGuildChannel(
        g.guildId,
        this.snapshot.channelEditorKind,
        cleanName,
        topic.trim(),
        '',
        this.snapshot.channelEditorKind === 'voice' ? userLimit : 0,
        this.snapshot.channelEditorKind === 'voice' ? bitrateKbps : 0,
        password ?? '',
        this.snapshot.channelEditorKind === 'voice' ? exposeVoicePresence : undefined
      );
      if (epoch !== this.sessionEpoch) {
        return;
      }
      this.snapshot.channelEditorBusy = false;
      if (res.ok && res.data !== null) {
        this.snapshot.channelEditorOpen = false;
        this.upsertChannelInGuild(g.guildId, res.data);
        if (res.data.kind === 'text') {
          this.selectTextChannel(res.data.channelId, password ?? '');
        }
      } else if (!res.ok) {
        this.hostCallbacks.onShowToast(res.errMsg);
      }
    }
    this.emitSnapshot();
  }

  public async submitCreateChannel(
    guildId: string,
    kind: string,
    name: string,
    topic: string = '',
    parentId: string = '',
    userLimit: number = 0,
    bitrateKbps: number = 64,
    password: string = '',
    exposeVoicePresence?: boolean
  ): Promise<HttpApiResult<GuildChannel>> {
    const cleanGuildId: string = guildId.trim();
    const cleanName: string = name.trim();
    if (cleanGuildId.length === 0 || cleanName.length === 0) {
      return HttpApiResult.failure<GuildChannel>(-1, 'Invalid channel parameters', '');
    }
    const epoch: number = this.sessionEpoch;
    const res: HttpApiResult<GuildChannel> = await this.httpClient.createGuildChannel(
      cleanGuildId,
      kind,
      cleanName,
      topic,
      parentId,
      userLimit,
      bitrateKbps,
      password,
      exposeVoicePresence
    );
    if (epoch !== this.sessionEpoch) {
      return HttpApiResult.failure<GuildChannel>(-1, 'Session changed', res.operationId, res.httpStatus);
    }
    if (res.ok && res.data !== null) {
      this.upsertChannelInGuild(cleanGuildId, res.data);
      if (
        res.data.kind === 'text' &&
        this.snapshot.selectedGuild !== null &&
        this.snapshot.selectedGuild.guildId === cleanGuildId
      ) {
        this.selectTextChannel(res.data.channelId, password);
      }
    } else if (!res.ok && res.errMsg.length > 0) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
    return res;
  }

  public async submitEditChannel(
    guildId: string,
    channelId: string,
    name?: string,
    topic?: string,
    userLimit?: number,
    bitrateKbps?: number,
    position?: number,
    password?: string,
    exposeVoicePresence?: boolean
  ): Promise<HttpApiResult<GuildChannel>> {
    const cleanGuildId: string = guildId.trim();
    const cleanChannelId: string = channelId.trim();
    if (cleanGuildId.length === 0 || cleanChannelId.length === 0) {
      return HttpApiResult.failure<GuildChannel>(-1, 'Invalid channel parameters', '');
    }
    const epoch: number = this.sessionEpoch;
    const res: HttpApiResult<GuildChannel> = await this.httpClient.updateGuildChannel(
      cleanGuildId,
      cleanChannelId,
      name,
      topic,
      userLimit,
      bitrateKbps,
      position,
      password,
      exposeVoicePresence
    );
    if (epoch !== this.sessionEpoch) {
      return HttpApiResult.failure<GuildChannel>(-1, 'Session changed', res.operationId, res.httpStatus);
    }
    if (res.ok && res.data !== null) {
      this.upsertChannelInGuild(cleanGuildId, res.data);
    } else if (!res.ok && res.errMsg.length > 0) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
    return res;
  }

  public async deleteTargetChannel(): Promise<void> {
    const gId: string = this.snapshot.dndTargetGuildId;
    const cId: string = this.snapshot.dndTargetChannelId;
    if (gId.length === 0 || cId.length === 0) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    this.snapshot.dndSheetOpen = false;
    const res = await this.httpClient.deleteGuildChannel(gId, cId);
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok) {
      this.removeChannelFromGuild(gId, cId);
    } else {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
  }

  // --- Member Context Menu (0%-200% Local Volume, Local Mute, Roles, Kick Voice) ---

  public openMemberContextMenu(userId: string, voiceChannelId: string = ''): void {
    const cleanUser: string = userId.trim();
    if (cleanUser.length === 0) {
      return;
    }
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    let member: GuildMember | null = null;
    if (g !== null) {
      const roster: Array<GuildMember> = this.membersByGuild.get(g.guildId) ?? [];
      for (let i: number = 0; i < roster.length; i++) {
        if (roster[i].userId === cleanUser) {
          member = copyGuildMember(roster[i]);
          break;
        }
      }
      if (member === null) {
        for (let i: number = 0; i < g.voiceStates.length; i++) {
          const vs: VoiceMemberState = g.voiceStates[i];
          if (vs.userId === cleanUser) {
            member = {
              guildId: g.guildId,
              userId: vs.userId,
              nickname: vs.nickname,
              signature: '',
              avatarColor: vs.avatarColor,
              avatarUrl: '',
              roleIds: [],
              roleBadge: vs.roleBadge,
              roleColor: '',
              isOwner: vs.userId === g.ownerUserId,
              online: true,
              presenceStatus: 'online',
              activeChannelId: vs.channelId,
              activeChannelName: '',
              screenSharing: vs.screenSharing,
              selfMuted: vs.selfMuted,
              selfDeafened: vs.selfDeafened,
              joinedAtMs: vs.joinedAtMs
            };
            break;
          }
        }
      }
    }
    if (member === null) {
      return;
    }

    const isOwner: boolean = g !== null && g.ownerUserId === this.sessionUserId;
    const isSelf: boolean = cleanUser === this.sessionUserId;
    const canManageRoles: boolean =
      g !== null && !isSelf && !member.isOwner && hasGuildPermission(g.myPermissions, isOwner, GUILD_PERM_MANAGE_ROLES);
    const resolvedVoiceCh: string =
      voiceChannelId.trim().length > 0 ? voiceChannelId.trim() : member.activeChannelId;
    const canKickVoice: boolean =
      g !== null &&
      !isSelf &&
      !member.isOwner &&
      resolvedVoiceCh.length > 0 &&
      hasGuildPermission(g.myPermissions, isOwner, GUILD_PERM_KICK_VOICE);

    const volPct: number = this.getLocalVolumePercentForUser(cleanUser);
    const locMuted: boolean = this.isUserLocallyMuted(cleanUser);
    const gain: number = BusinessNativeBridge.guildParticipantVolumeToLinearGain(volPct);

    this.draftMemberRoleIds = new Set<string>();
    for (let i: number = 0; i < member.roleIds.length; i++) {
      this.draftMemberRoleIds.add(member.roleIds[i]);
    }
    if (g !== null) {
      this.roleOptionsModel.syncRoles(g.roles, this.draftMemberRoleIds, canManageRoles);
    }

    this.snapshot.memberMenuOpen = true;
    this.snapshot.memberMenuTarget = member;
    this.snapshot.memberMenuVoiceChannelId = resolvedVoiceCh;
    this.snapshot.memberMenuVolumePct = volPct;
    this.snapshot.memberMenuLinearGainText = gain.toFixed(2);
    this.snapshot.memberMenuLocallyMuted = locMuted;
    this.snapshot.memberMenuCanManageRoles = canManageRoles;
    this.snapshot.memberMenuCanKickVoice = canKickVoice;
    this.emitSnapshot();
  }

  public closeMemberContextMenu(): void {
    this.snapshot.memberMenuOpen = false;
    this.snapshot.memberMenuTarget = null;
    this.emitSnapshot();
  }

  public setMemberLocalVolume(pct: number, persist: boolean = true): void {
    const target: GuildMember | null = this.snapshot.memberMenuTarget;
    if (target === null) {
      return;
    }
    const cleanUid: string = target.userId.trim();
    if (cleanUid.length === 0) {
      return;
    }
    const clamped: number = BusinessNativeBridge.guildClampParticipantVolumePercent(Math.round(pct));
    const gain: number = BusinessNativeBridge.guildParticipantVolumeToLinearGain(clamped);
    if (clamped === 100) {
      this.participantLocalVolumes.delete(cleanUid);
    } else {
      this.participantLocalVolumes.set(cleanUid, clamped);
    }
    const curMuted: boolean = this.isUserLocallyMuted(cleanUid);
    this.meetingEngine.setParticipantLocalAudioGain(cleanUid, clamped, curMuted);
    this.snapshot.memberMenuVolumePct = clamped;
    this.snapshot.memberMenuLinearGainText = gain.toFixed(2);
    if (persist) {
      this.persistAccountScopedParticipantAudioPrefs();
      this.refreshMemberRosterModel();
      this.refreshVoiceStageProjection();
    }
    this.emitSnapshot();
  }

  public toggleMemberLocalMute(): void {
    const target: GuildMember | null = this.snapshot.memberMenuTarget;
    if (target === null) {
      return;
    }
    const cleanUid: string = target.userId.trim();
    if (cleanUid.length === 0) {
      return;
    }
    const nextMuted: boolean = !this.isUserLocallyMuted(cleanUid);
    if (nextMuted) {
      this.participantLocalMutes.add(cleanUid);
    } else {
      this.participantLocalMutes.delete(cleanUid);
    }
    const curVol: number = this.getLocalVolumePercentForUser(cleanUid);
    this.meetingEngine.setParticipantLocalAudioGain(cleanUid, curVol, nextMuted);
    this.persistAccountScopedParticipantAudioPrefs();
    this.snapshot.memberMenuLocallyMuted = nextMuted;
    this.refreshMemberRosterModel();
    this.refreshVoiceStageProjection();
    this.emitSnapshot();
  }

  public toggleDraftMemberRole(roleId: string, nextChecked: boolean): void {
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    if (g === null || !this.snapshot.memberMenuCanManageRoles) {
      return;
    }
    if (nextChecked) {
      this.draftMemberRoleIds.add(roleId);
    } else {
      this.draftMemberRoleIds.delete(roleId);
    }
    this.roleOptionsModel.syncRoles(g.roles, this.draftMemberRoleIds, true);
  }

  public async saveMemberRoles(): Promise<void> {
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    const target: GuildMember | null = this.snapshot.memberMenuTarget;
    if (g === null || target === null) {
      return;
    }
    const roleIds: Array<string> = [];
    this.draftMemberRoleIds.forEach((rid: string): void => {
      roleIds.push(rid);
    });
    const epoch: number = this.sessionEpoch;
    const res = await this.httpClient.updateGuildMemberRoles(g.guildId, target.userId, roleIds);
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (res.ok) {
      this.snapshot.memberMenuOpen = false;
      this.loadGuildMembersAsync(g.guildId).catch(() => {});
      this.emitSnapshot();
    } else {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
  }

  public async kickTargetMemberFromVoice(): Promise<void> {
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    const target: GuildMember | null = this.snapshot.memberMenuTarget;
    const vCh: string = this.snapshot.memberMenuVoiceChannelId;
    if (g === null || target === null || vCh.length === 0) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    this.snapshot.memberMenuOpen = false;
    this.emitSnapshot();
    const res = await this.httpClient.kickVoiceMember(g.guildId, vCh, target.userId);
    if (epoch !== this.sessionEpoch) {
      return;
    }
    if (!res.ok) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
  }

  // --- Dual-Column Server Template Wizard ---

  private reloadTemplatesCatalog(langCode: string): void {
    const rawJson: string = BusinessNativeBridge.guildBuildTemplatesCatalogJson(langCode);
    this.templatesCatalog = OpenMeetingJsonParsers.parseGuildTemplatesCatalog(rawJson);
    let chosen: GuildTemplateItem | null = null;
    for (let i: number = 0; i < this.templatesCatalog.templates.length; i++) {
      if (this.templatesCatalog.templates[i].key === this.selectedTemplateKey) {
        chosen = this.templatesCatalog.templates[i];
        break;
      }
    }
    if (chosen === null && this.templatesCatalog.templates.length > 0) {
      chosen = this.templatesCatalog.templates[0];
      this.selectedTemplateKey = chosen.key;
    }
    this.snapshot.selectedTemplate = chosen;
    this.templateCardsModel.syncTemplates(this.templatesCatalog.templates, this.selectedTemplateKey);
    this.templatePreviewModel.syncTemplateBlueprint(chosen, langCode);
  }

  public openTemplateWizard(tab: 'create' | 'join' = 'create'): void {
    this.reloadTemplatesCatalog(this.langCode);
    this.snapshot.wizardOpen = true;
    this.snapshot.wizardTab = tab;
    this.snapshot.wizardBusy = false;
    this.snapshot.wizardError = '';
    this.emitSnapshot();
  }

  public closeTemplateWizard(): void {
    this.snapshot.wizardOpen = false;
    this.snapshot.wizardError = '';
    this.emitSnapshot();
  }

  public setWizardTab(tab: 'create' | 'join'): void {
    this.snapshot.wizardTab = tab;
    this.snapshot.wizardError = '';
    this.emitSnapshot();
  }

  public selectTemplateInWizard(key: string): void {
    this.selectedTemplateKey = key;
    let chosen: GuildTemplateItem | null = null;
    for (let i: number = 0; i < this.templatesCatalog.templates.length; i++) {
      if (this.templatesCatalog.templates[i].key === key) {
        chosen = this.templatesCatalog.templates[i];
        break;
      }
    }
    this.snapshot.selectedTemplate = chosen;
    this.templateCardsModel.syncTemplates(this.templatesCatalog.templates, key);
    this.templatePreviewModel.syncTemplateBlueprint(chosen, this.langCode);
    this.emitSnapshot();
  }

  public async submitCreateGuildFromWizard(
    name: string,
    regionTag: string,
    inviteOnly?: boolean,
    iconUrl: string = ''
  ): Promise<void> {
    const cleanName: string = name.trim();
    const tpl: GuildTemplateItem | null = this.snapshot.selectedTemplate;
    if (cleanName.length === 0 || tpl === null || this.snapshot.wizardBusy) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    this.snapshot.wizardBusy = true;
    this.snapshot.wizardError = '';
    this.emitSnapshot();

    const res = await this.httpClient.createGuild(
      cleanName,
      tpl.key,
      tpl.iconText,
      tpl.iconColor,
      regionTag.trim().length > 0 ? regionTag.trim() : 'cn-lowlatency',
      inviteOnly,
      iconUrl
    );
    if (epoch !== this.sessionEpoch) {
      return;
    }
    this.snapshot.wizardBusy = false;
    if (res.ok && res.data !== null) {
      this.snapshot.wizardOpen = false;
      this.upsertGuildSnapshot(res.data);
      this.syncGuildWatchSubscriptions();
      this.selectGuild(res.data.guildId, true);
    } else {
      this.snapshot.wizardError = res.errMsg;
      this.emitSnapshot();
    }
  }

  public async createGuild(
    name: string,
    templateKey: string,
    iconText: string = '',
    iconColor: string = '',
    regionTag: string = '',
    inviteOnly?: boolean,
    iconUrl: string = ''
  ): Promise<HttpApiResult<GuildSnapshot>> {
    const cleanName: string = name.trim();
    if (cleanName.length === 0) {
      return HttpApiResult.failure<GuildSnapshot>(-1, 'Invalid guild name', '');
    }
    const epoch: number = this.sessionEpoch;
    const res: HttpApiResult<GuildSnapshot> = await this.httpClient.createGuild(
      cleanName,
      templateKey,
      iconText,
      iconColor,
      regionTag.trim().length > 0 ? regionTag.trim() : 'cn-lowlatency',
      inviteOnly,
      iconUrl
    );
    if (epoch !== this.sessionEpoch) {
      return HttpApiResult.failure<GuildSnapshot>(-1, 'Session changed', res.operationId, res.httpStatus);
    }
    if (res.ok && res.data !== null) {
      this.upsertGuildSnapshot(res.data);
      this.syncGuildWatchSubscriptions();
      this.selectGuild(res.data.guildId, true);
    } else if (!res.ok && res.errMsg.length > 0) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
    return res;
  }

  // --- Guild Administration, Roles, Moderation & Media Upload ---

  public async updateGuild(patch: UpdateGuildPatch): Promise<HttpApiResult<GuildSnapshot>> {
    const cleanGuildId: string = patch.guildId.trim();
    if (cleanGuildId.length === 0) {
      return HttpApiResult.failure<GuildSnapshot>(-1, 'Invalid guildId', '');
    }
    const epoch: number = this.sessionEpoch;
    const res: HttpApiResult<GuildSnapshot> = await this.httpClient.updateGuild(patch);
    if (epoch !== this.sessionEpoch) {
      return HttpApiResult.failure<GuildSnapshot>(-1, 'Session changed', res.operationId, res.httpStatus);
    }
    if (res.ok && res.data !== null) {
      this.upsertGuildSnapshot(res.data);
      if (this.snapshot.activeVoiceGuildId === res.data.guildId) {
        this.snapshot.activeVoiceGuildName = res.data.name;
      }
      this.refreshRailModel();
      this.refreshChannelTreeModel();
      this.emitSnapshot();
    } else if (!res.ok && res.errMsg.length > 0) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
    return res;
  }

  public async deleteGuild(guildId: string): Promise<HttpApiResult<string>> {
    const cleanGuildId: string = guildId.trim();
    if (cleanGuildId.length === 0) {
      return HttpApiResult.failure<string>(-1, 'Invalid guildId', '');
    }
    const epoch: number = this.sessionEpoch;
    this.snapshot.dndSheetOpen = false;
    if (
      this.snapshot.activeVoiceGuildId === cleanGuildId ||
      this.pendingVoiceJoinGuildId === cleanGuildId
    ) {
      await this.leaveActiveVoice(false);
      if (epoch !== this.sessionEpoch) {
        return HttpApiResult.failure<string>(-1, 'Session changed', '');
      }
    }
    const res: HttpApiResult<string> = await this.httpClient.deleteGuild(cleanGuildId);
    if (epoch !== this.sessionEpoch) {
      return HttpApiResult.failure<string>(-1, 'Session changed', res.operationId, res.httpStatus);
    }
    if (res.ok) {
      this.removeGuildLocal(cleanGuildId);
    } else if (res.errMsg.length > 0) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
    return res;
  }

  private removeMemberLocalAndRefresh(guildId: string, targetUserId: string): void {
    const roster: Array<GuildMember> | undefined = this.membersByGuild.get(guildId);
    if (roster !== undefined) {
      const nextRoster: Array<GuildMember> = [];
      for (let i: number = 0; i < roster.length; i++) {
        if (roster[i].userId !== targetUserId) {
          nextRoster.push(roster[i]);
        }
      }
      this.membersByGuild.set(guildId, nextRoster);
    }
    const g: GuildSnapshot | null = this.findGuild(guildId);
    if (g !== null) {
      const nextVoice: Array<VoiceMemberState> = [];
      for (let i: number = 0; i < g.voiceStates.length; i++) {
        if (g.voiceStates[i].userId !== targetUserId) {
          nextVoice.push(g.voiceStates[i]);
        }
      }
      g.voiceStates = nextVoice;
      this.syncSelectedGuildFromMaster(guildId);
    }
    if (
      this.snapshot.memberMenuOpen &&
      this.snapshot.memberMenuTarget !== null &&
      this.snapshot.memberMenuTarget.userId === targetUserId &&
      this.snapshot.selectedGuild !== null &&
      this.snapshot.selectedGuild.guildId === guildId
    ) {
      this.snapshot.memberMenuOpen = false;
      this.snapshot.memberMenuTarget = null;
    }
    if (
      (this.snapshot.selectedGuild !== null && this.snapshot.selectedGuild.guildId === guildId) ||
      this.snapshot.activeVoiceGuildId === guildId
    ) {
      this.refreshActiveGuildProjections();
    }
    this.emitSnapshot();
    this.loadGuildMembersAsync(guildId).catch(() => {});
  }

  public async kickGuildMember(guildId: string, targetUserId: string): Promise<HttpApiResult<boolean>> {
    const cleanGuildId: string = guildId.trim();
    const cleanTargetUserId: string = targetUserId.trim();
    if (cleanGuildId.length === 0 || cleanTargetUserId.length === 0) {
      return HttpApiResult.failure<boolean>(-1, 'Invalid guild member parameters', '');
    }
    const epoch: number = this.sessionEpoch;
    const res: HttpApiResult<boolean> = await this.httpClient.kickGuildMember(
      cleanGuildId,
      cleanTargetUserId
    );
    if (epoch !== this.sessionEpoch) {
      return HttpApiResult.failure<boolean>(-1, 'Session changed', res.operationId, res.httpStatus);
    }
    if (res.ok) {
      this.removeMemberLocalAndRefresh(cleanGuildId, cleanTargetUserId);
    } else if (res.errMsg.length > 0) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
    return res;
  }

  public async upsertGuildRole(input: UpsertGuildRoleInput): Promise<HttpApiResult<UpsertGuildRoleResult>> {
    const cleanGuildId: string = input.guildId.trim();
    if (cleanGuildId.length === 0 || input.name.trim().length === 0) {
      return HttpApiResult.failure<UpsertGuildRoleResult>(-1, 'Invalid role parameters', '');
    }
    const epoch: number = this.sessionEpoch;
    const res: HttpApiResult<UpsertGuildRoleResult> = await this.httpClient.upsertGuildRole(input);
    if (epoch !== this.sessionEpoch) {
      return HttpApiResult.failure<UpsertGuildRoleResult>(
        -1,
        'Session changed',
        res.operationId,
        res.httpStatus
      );
    }
    if (res.ok && res.data !== null) {
      const g: GuildSnapshot | null = this.findGuild(cleanGuildId);
      if (g !== null) {
        if (res.data.roles.length > 0) {
          const rolesCopy: Array<GuildRole> = [];
          for (let i: number = 0; i < res.data.roles.length; i++) {
            rolesCopy.push(copyGuildRole(res.data.roles[i]));
          }
          g.roles = rolesCopy;
        } else {
          const roleCopy: GuildRole = copyGuildRole(res.data.role);
          let replaced: boolean = false;
          for (let i: number = 0; i < g.roles.length; i++) {
            if (g.roles[i].roleId === roleCopy.roleId) {
              g.roles[i] = roleCopy;
              replaced = true;
              break;
            }
          }
          if (!replaced) {
            g.roles.push(roleCopy);
          }
        }
        if (g.ownerUserId !== this.sessionUserId) {
          let recomputed: number = 0;
          let matchedRoleBasis: boolean = false;
          for (let i: number = 0; i < g.roles.length; i++) {
            const r: GuildRole = g.roles[i];
            if (r.key === 'member' || g.myRoleIds.indexOf(r.roleId) >= 0) {
              recomputed = recomputed | r.permissions;
              matchedRoleBasis = true;
            }
          }
          if (matchedRoleBasis) {
            g.myPermissions = recomputed;
          }
        }
        this.syncSelectedGuildFromMaster(cleanGuildId);
        this.refreshChannelTreeModel();
        if (
          this.snapshot.memberMenuOpen &&
          this.snapshot.selectedGuild !== null &&
          this.snapshot.selectedGuild.guildId === cleanGuildId
        ) {
          this.roleOptionsModel.syncRoles(
            g.roles,
            this.draftMemberRoleIds,
            this.snapshot.memberMenuCanManageRoles
          );
        }
        this.emitSnapshot();
      }
    } else if (!res.ok && res.errMsg.length > 0) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
    return res;
  }

  public async deleteGuildRole(
    guildId: string,
    roleId: string
  ): Promise<HttpApiResult<DeleteGuildRoleResult>> {
    const cleanGuildId: string = guildId.trim();
    const cleanRoleId: string = roleId.trim();
    if (cleanGuildId.length === 0 || cleanRoleId.length === 0) {
      return HttpApiResult.failure<DeleteGuildRoleResult>(-1, 'Invalid role parameters', '');
    }
    const epoch: number = this.sessionEpoch;
    const res: HttpApiResult<DeleteGuildRoleResult> = await this.httpClient.deleteGuildRole(
      cleanGuildId,
      cleanRoleId
    );
    if (epoch !== this.sessionEpoch) {
      return HttpApiResult.failure<DeleteGuildRoleResult>(
        -1,
        'Session changed',
        res.operationId,
        res.httpStatus
      );
    }
    if (res.ok && res.data !== null) {
      const g: GuildSnapshot | null = this.findGuild(cleanGuildId);
      if (g !== null) {
        if (res.data.roles.length > 0) {
          const rolesCopy: Array<GuildRole> = [];
          for (let i: number = 0; i < res.data.roles.length; i++) {
            rolesCopy.push(copyGuildRole(res.data.roles[i]));
          }
          g.roles = rolesCopy;
        } else {
          const remainingRoles: Array<GuildRole> = [];
          for (let i: number = 0; i < g.roles.length; i++) {
            if (g.roles[i].roleId !== cleanRoleId) {
              remainingRoles.push(g.roles[i]);
            }
          }
          g.roles = remainingRoles;
        }
        let removedSelfRole: boolean = false;
        const remainingMyRoleIds: Array<string> = [];
        for (let i: number = 0; i < g.myRoleIds.length; i++) {
          if (g.myRoleIds[i] !== cleanRoleId) {
            remainingMyRoleIds.push(g.myRoleIds[i]);
          } else {
            removedSelfRole = true;
          }
        }
        g.myRoleIds = remainingMyRoleIds;
        if (g.ownerUserId !== this.sessionUserId) {
          let recomputed: number = 0;
          let matchedRoleBasis: boolean = false;
          for (let i: number = 0; i < g.roles.length; i++) {
            const r: GuildRole = g.roles[i];
            if (r.key === 'member' || g.myRoleIds.indexOf(r.roleId) >= 0) {
              recomputed = recomputed | r.permissions;
              matchedRoleBasis = true;
            }
          }
          if (matchedRoleBasis || removedSelfRole) {
            g.myPermissions = recomputed;
          }
        }
        this.draftMemberRoleIds.delete(cleanRoleId);
        this.syncSelectedGuildFromMaster(cleanGuildId);
        this.refreshChannelTreeModel();
        if (
          this.snapshot.memberMenuOpen &&
          this.snapshot.selectedGuild !== null &&
          this.snapshot.selectedGuild.guildId === cleanGuildId
        ) {
          this.roleOptionsModel.syncRoles(
            g.roles,
            this.draftMemberRoleIds,
            this.snapshot.memberMenuCanManageRoles
          );
        }
        this.emitSnapshot();
        if (this.snapshot.selectedGuild !== null && this.snapshot.selectedGuild.guildId === cleanGuildId) {
          this.loadGuildMembersAsync(cleanGuildId).catch(() => {});
        }
      }
    } else if (!res.ok && res.errMsg.length > 0) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
    return res;
  }

  public async listGuildBans(
    guildId: string,
    keyword: string = ''
  ): Promise<HttpApiResult<Array<GuildBan>>> {
    const cleanGuildId: string = guildId.trim();
    if (cleanGuildId.length === 0) {
      return HttpApiResult.failure<Array<GuildBan>>(-1, 'Invalid guildId', '');
    }
    const epoch: number = this.sessionEpoch;
    const res: HttpApiResult<Array<GuildBan>> = await this.httpClient.listGuildBans(cleanGuildId, keyword);
    if (epoch !== this.sessionEpoch) {
      return HttpApiResult.failure<Array<GuildBan>>(-1, 'Session changed', res.operationId, res.httpStatus);
    }
    if (res.ok && res.data !== null) {
      const normalized: Array<GuildBan> = [];
      for (let i: number = 0; i < res.data.length; i++) {
        normalized.push(this.normalizeGuildBanMedia(res.data[i]));
      }
      return HttpApiResult.success<Array<GuildBan>>(normalized, res.operationId, res.httpStatus);
    }
    if (!res.ok && res.errMsg.length > 0) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
    return res;
  }

  public async banGuildMember(
    guildId: string,
    targetUserId: string,
    reason: string = ''
  ): Promise<HttpApiResult<GuildBan>> {
    const cleanGuildId: string = guildId.trim();
    const cleanTargetUserId: string = targetUserId.trim();
    if (cleanGuildId.length === 0 || cleanTargetUserId.length === 0) {
      return HttpApiResult.failure<GuildBan>(-1, 'Invalid ban parameters', '');
    }
    const epoch: number = this.sessionEpoch;
    const res: HttpApiResult<GuildBan> = await this.httpClient.banGuildMember(
      cleanGuildId,
      cleanTargetUserId,
      reason
    );
    if (epoch !== this.sessionEpoch) {
      return HttpApiResult.failure<GuildBan>(-1, 'Session changed', res.operationId, res.httpStatus);
    }
    if (res.ok && res.data !== null) {
      this.removeMemberLocalAndRefresh(cleanGuildId, cleanTargetUserId);
      return HttpApiResult.success<GuildBan>(
        this.normalizeGuildBanMedia(res.data),
        res.operationId,
        res.httpStatus
      );
    }
    if (!res.ok && res.errMsg.length > 0) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
    return res;
  }

  public async unbanGuildMember(
    guildId: string,
    targetUserId: string
  ): Promise<HttpApiResult<boolean>> {
    const cleanGuildId: string = guildId.trim();
    const cleanTargetUserId: string = targetUserId.trim();
    if (cleanGuildId.length === 0 || cleanTargetUserId.length === 0) {
      return HttpApiResult.failure<boolean>(-1, 'Invalid unban parameters', '');
    }
    const epoch: number = this.sessionEpoch;
    const res: HttpApiResult<boolean> = await this.httpClient.unbanGuildMember(
      cleanGuildId,
      cleanTargetUserId
    );
    if (epoch !== this.sessionEpoch) {
      return HttpApiResult.failure<boolean>(-1, 'Session changed', res.operationId, res.httpStatus);
    }
    if (!res.ok && res.errMsg.length > 0) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
    return res;
  }

  /**
   * Uploads base64-encoded media to the backend `/media/upload` endpoint.
   * Preserves the server-returned relative URL (`/media/m_...`) on `UploadedMediaInfo.url`
   * so callers can pass it directly to write endpoints (`sendChannelMessage`, `updateGuild`);
   * use `resolveMediaUrl(info.url)` or `resolveChannelMediaUrl(...)` when rendering.
   */
  public async uploadMedia(
    dataBase64: string,
    mimeType: string = 'image/png',
    width: number = 0,
    height: number = 0
  ): Promise<HttpApiResult<UploadedMediaInfo>> {
    const cleanBase64: string = dataBase64.trim();
    if (cleanBase64.length === 0) {
      return HttpApiResult.failure<UploadedMediaInfo>(-1, 'Empty media payload', '');
    }
    const effectiveMime: string = mimeType.trim().length > 0 ? mimeType.trim() : 'image/png';
    const epoch: number = this.sessionEpoch;
    this.syncActiveMediaBaseUrl();
    const res: HttpApiResult<UploadedMediaInfo> = await this.httpClient.uploadMedia(
      cleanBase64,
      effectiveMime,
      width,
      height
    );
    if (epoch !== this.sessionEpoch) {
      return HttpApiResult.failure<UploadedMediaInfo>(
        -1,
        'Session changed',
        res.operationId,
        res.httpStatus
      );
    }
    if (!res.ok && res.errMsg.length > 0) {
      this.hostCallbacks.onShowToast(res.errMsg);
    }
    return res;
  }

  public async submitJoinGuildByInviteFromWizard(codeOrId: string): Promise<void> {
    const clean: string = codeOrId.trim();
    if (clean.length === 0 || this.snapshot.wizardBusy) {
      return;
    }
    const epoch: number = this.sessionEpoch;
    this.snapshot.wizardBusy = true;
    this.snapshot.wizardError = '';
    this.emitSnapshot();

    const res = await this.httpClient.joinGuildByInvite(clean);
    if (epoch !== this.sessionEpoch) {
      return;
    }
    this.snapshot.wizardBusy = false;
    if (res.ok && res.data !== null) {
      this.snapshot.wizardOpen = false;
      this.upsertGuildSnapshot(res.data);
      this.syncGuildWatchSubscriptions();
      this.selectGuild(res.data.guildId, true);
    } else {
      this.snapshot.wizardError = res.errMsg;
      this.emitSnapshot();
    }
  }

  // --- Quick Switcher ---

  public openQuickSwitcher(): void {
    this.snapshot.quickSwitcherOpen = true;
    this.quickSwitcherModel.syncTargets(
      this.guilds,
      this.dmThreads,
      '',
      ChannelStrings.tr('ch_rail_friends_dm', this.langCode)
    );
    this.emitSnapshot();
  }

  public closeQuickSwitcher(): void {
    this.snapshot.quickSwitcherOpen = false;
    this.emitSnapshot();
  }

  public updateQuickSwitcherQuery(query: string): void {
    this.quickSwitcherModel.syncTargets(
      this.guilds,
      this.dmThreads,
      query,
      ChannelStrings.tr('ch_rail_friends_dm', this.langCode)
    );
  }

  public chooseQuickSwitcherItem(item: QuickSwitcherRowItem): void {
    this.snapshot.quickSwitcherOpen = false;
    if (item.targetKind === QuickSwitcherTargetKind.FRIENDS_HOME) {
      this.selectFriendsDmPane();
      return;
    }
    if (item.targetKind === QuickSwitcherTargetKind.DM_THREAD) {
      this.openDmByThread(item.threadId, item.peerUserId).catch(() => {});
      return;
    }
    if (item.targetKind === QuickSwitcherTargetKind.GUILD) {
      this.selectGuild(item.guildId, true);
      return;
    }
    if (item.targetKind === QuickSwitcherTargetKind.TEXT_CHANNEL) {
      this.selectGuild(item.guildId, false);
      this.selectTextChannel(item.channelId);
      return;
    }
    if (item.targetKind === QuickSwitcherTargetKind.VOICE_CHANNEL) {
      this.joinOrOpenVoiceStage(item.guildId, item.channelId).catch(() => {});
    }
  }

  // --- Real-Time WebSocket Event Ingestion ---

  private async reconcileAfterReconnect(): Promise<void> {
    await this.refreshMessageDirectory(this.snapshot.selectedGuild === null && this.snapshot.selectedDmThread === null);
  }

  private handleStreamEvent(evt: UserStreamEvent): void {
    if (this.sessionUserId.length === 0) {
      return;
    }
    if (evt.kind === UserStreamEventKind.HELLO) {
      // Full reset and ordinary reconnect must reconcile both guilds and private threads.
      this.reconcileAfterReconnect().catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'hello.reconcileAfterReconnect', err);
      });
      return;
    }

    if (evt.kind === UserStreamEventKind.GUILD_JOINED) {
      const rec: Record<string, Object> | null = JsonFieldReader.parseRecord(evt.rawPayloadJson);
      if (rec !== null) {
        const snap: GuildSnapshot | null = OpenMeetingJsonParsers.parseGuildSnapshot(rec);
        if (snap !== null) {
          this.upsertGuildSnapshot(snap);
          this.syncGuildWatchSubscriptions();
          this.refreshRailModel();
          this.emitSnapshot();
          return;
        }
      }
      this.bootstrapNetworkData().catch(() => {});
      return;
    }

    if (evt.kind === UserStreamEventKind.GUILD_LEFT) {
      const rec: Record<string, Object> | null = JsonFieldReader.parseRecord(evt.rawPayloadJson);
      const gid: string = rec !== null
        ? (JsonFieldReader.str(rec, 'guildId').trim() || JsonFieldReader.str(rec, 'guildID').trim())
        : '';
      const targetUid: string = rec !== null
        ? (JsonFieldReader.str(rec, 'userId').trim() || JsonFieldReader.str(rec, 'targetUserId').trim())
        : '';
      if (gid.length > 0) {
        if (targetUid.length > 0 && this.sessionUserId.length > 0 && targetUid !== this.sessionUserId) {
          this.removeMemberLocalAndRefresh(gid, targetUid);
        } else {
          if (this.snapshot.activeVoiceGuildId === gid) {
            this.leaveActiveVoice(false).catch(() => {});
          }
          this.removeGuildLocal(gid);
        }
      }
      return;
    }

    if (evt.kind === UserStreamEventKind.GUILD_STRUCTURE_UPDATED) {
      const parsed = OpenMeetingJsonParsers.parseGuildStructureUpdatedWs(evt.rawPayloadJson);
      if (parsed !== null) {
        if (parsed.action === 'channel_deleted' && parsed.channelId.length > 0) {
          this.removeChannelFromGuild(parsed.guildId, parsed.channelId);
        } else if (parsed.channel !== null) {
          this.upsertChannelInGuild(parsed.guildId, parsed.channel);
        } else {
          this.bootstrapNetworkData().catch(() => {});
        }
      }
      return;
    }

    if (evt.kind === UserStreamEventKind.GUILD_MEMBER_ROLE_UPDATED) {
      const parsed = OpenMeetingJsonParsers.parseGuildMemberRoleUpdatedWs(evt.rawPayloadJson);
      if (parsed !== null) {
        const g: GuildSnapshot | null = this.findGuild(parsed.guildId);
        if (g !== null && parsed.targetUserId === this.sessionUserId) {
          g.myRoleIds = copyStringList(parsed.roleIds);
          g.myPermissions = parsed.permissions;
          this.syncSelectedGuildFromMaster(g.guildId);
          this.refreshChannelTreeModel();
        }
        if (this.snapshot.selectedGuild !== null && this.snapshot.selectedGuild.guildId === parsed.guildId) {
          this.loadGuildMembersAsync(parsed.guildId).catch(() => {});
        }
        this.emitSnapshot();
      }
      return;
    }

    if (evt.kind === UserStreamEventKind.GUILD_VOICE_STATE_UPDATED) {
      const parsed = OpenMeetingJsonParsers.parseVoiceStateUpdatedWs(evt.rawPayloadJson);
      if (parsed === null || parsed.voiceState.channelId.length === 0) {
        return;
      }
      const g: GuildSnapshot | null = this.findGuild(parsed.voiceState.guildId);
      if (g === null) {
        return;
      }
      const state: VoiceMemberState = parsed.voiceState;
      const self: boolean = state.userId === this.sessionUserId;
      const activeSelf: boolean = self && this.snapshot.activeVoiceGuildId === g.guildId &&
        this.snapshot.activeVoiceChannelId.length > 0;
      const departures: Map<string, number> | null = this.pendingPeerDepartures;
      if (!self && parsed.left && state.joinedAtMs > 0 && departures !== null &&
        this.pendingVoiceJoinGuildId === g.guildId) {
        const previousLeave: number | undefined = departures.get(state.userId);
        if (previousLeave === undefined && departures.size >= MAX_VOICE_ADMISSION_DEPARTURES) {
          // Keep the live roster if the HTTP snapshot can no longer be reconciled.
          this.pendingPeerDepartures = null;
        } else if (previousLeave === undefined || state.joinedAtMs > previousLeave) {
          departures.set(state.userId, state.joinedAtMs);
        }
      }
      if (self && (!activeSelf || this.snapshot.activeVoiceChannelId !== state.channelId) &&
        this.pendingVoiceJoinGuildId === g.guildId && this.pendingVoiceJoinChannelId === state.channelId) {
        if (parsed.left && state.joinedAtMs > 0) this.pendingVoiceRemovals.add(state.joinedAtMs);
        return;
      }
      if (activeSelf && this.snapshot.activeVoiceChannelId !== state.channelId) return;

      // The server's admission timestamp disambiguates A -> B -> A, even if
      // the local roster has been refreshed since the second admission.
      const previous: VoiceMemberState | undefined = g.voiceStates.find((m: VoiceMemberState): boolean =>
        m.userId === state.userId);
      const joinedAt: number = activeSelf && this.activeVoiceJoinedAtMs > 0 ? this.activeVoiceJoinedAtMs :
        (previous === undefined ? 0 : previous.joinedAtMs);
      if (joinedAt > 0 && (state.joinedAtMs < joinedAt ||
        ((parsed.left || activeSelf) && state.joinedAtMs !== joinedAt))) return;

      const nextStates: Array<VoiceMemberState> = [];
      for (let i: number = 0; i < g.voiceStates.length; i++) {
        if (g.voiceStates[i].userId !== parsed.voiceState.userId ||
          (parsed.left && g.voiceStates[i].channelId !== parsed.voiceState.channelId)) {
          nextStates.push(g.voiceStates[i]);
        }
      }
      if (!parsed.left) {
        if (activeSelf && this.snapshot.voiceConnected) {
          parsed.voiceState.selfMuted = !this.latestEngineState.micEnabled;
        }
        nextStates.push(parsed.voiceState);
      }
      g.voiceStates = nextStates;
      this.syncSelectedGuildFromMaster(g.guildId);

      if (parsed.left && activeSelf && (this.snapshot.voiceConnected || this.snapshot.voiceConnecting)) {
        this.handleVoiceRoomEnded();
        return;
      }

      this.refreshActiveGuildProjections();
      this.refreshVoiceStageProjection();
      this.emitSnapshot();
      return;
    }

    if (
      evt.kind === UserStreamEventKind.CHANNEL_MESSAGE_CREATED ||
      evt.kind === UserStreamEventKind.CHANNEL_MESSAGE_UPDATED
    ) {
      const rec: Record<string, Object> | null = JsonFieldReader.parseRecord(evt.rawPayloadJson);
      if (rec !== null) {
        const msg: ChannelMessage | null = OpenMeetingJsonParsers.parseChannelMessage(rec);
        if (msg !== null) {
          this.ingestChannelMessage(msg, evt.kind === UserStreamEventKind.CHANNEL_MESSAGE_CREATED);
        }
      }
      return;
    }

    if (evt.kind === UserStreamEventKind.CHANNEL_MESSAGE_DELETED) {
      const parsed = OpenMeetingJsonParsers.parseChannelMessageDeletedWs(evt.rawPayloadJson);
      if (parsed !== null) {
        this.markMessageDeletedInCache(
          parsed.channelId,
          parsed.messageId,
          parsed.guildId,
          parsed.seq ?? 0
        );
      }
      return;
    }

    if (evt.kind === UserStreamEventKind.DM_MESSAGE_CREATED) {
      const rec: Record<string, Object> | null = JsonFieldReader.parseRecord(evt.rawPayloadJson);
      if (rec !== null) {
        const threadObj: Record<string, Object> | null = JsonFieldReader.obj(rec, 'thread');
        if (threadObj !== null) {
          const parsedThread: DmThread | null = OpenMeetingJsonParsers.parseDmThread(threadObj);
          if (parsedThread !== null) {
            this.upsertDmThread(parsedThread);
          }
        }
        const parsedMsg: DmMessage | null = OpenMeetingJsonParsers.parseDmMessage(rec);
        if (parsedMsg !== null) {
          this.ingestDmMessage(parsedMsg);
        }
      }
    }
  }

  // --- Internal State Mutation & MVD Projection Helpers ---

  private findGuild(guildId: string): GuildSnapshot | null {
    for (let i: number = 0; i < this.guilds.length; i++) {
      if (this.guilds[i].guildId === guildId) {
        return this.guilds[i];
      }
    }
    return null;
  }

  private findChannel(guildId: string, channelId: string): GuildChannel | null {
    const g: GuildSnapshot | null = this.findGuild(guildId);
    if (g === null) {
      return null;
    }
    for (let i: number = 0; i < g.channels.length; i++) {
      if (g.channels[i].channelId === channelId) {
        return g.channels[i];
      }
    }
    return null;
  }

  private upsertGuildSnapshot(snap: GuildSnapshot): void {
    const copy: GuildSnapshot = copyGuildSnapshot(snap);
    this.pendingDirectory?.noteGuild(copy.guildId, copy);
    let replaced: boolean = false;
    for (let i: number = 0; i < this.guilds.length; i++) {
      if (this.guilds[i].guildId === copy.guildId) {
        this.guilds[i] = copy;
        replaced = true;
        break;
      }
    }
    if (!replaced) {
      this.guilds.push(copy);
    }
    this.syncSelectedGuildFromMaster(copy.guildId);
    this.scheduleNextDndExpiryRefresh();
  }

  private removeGuildLocal(guildId: string): void {
    this.pendingDirectory?.noteGuild(guildId, null);
    const remaining: Array<GuildSnapshot> = [];
    for (let i: number = 0; i < this.guilds.length; i++) {
      if (this.guilds[i].guildId !== guildId) {
        remaining.push(this.guilds[i]);
      } else {
        for (let c: number = 0; c < this.guilds[i].channels.length; c++) {
          this.messagesByChannel.delete(this.guilds[i].channels[c].channelId);
          this.channelHistory.forget(this.guilds[i].channels[c].channelId);
        }
      }
    }
    this.guilds = remaining;
    this.membersByGuild.delete(guildId);
    this.syncGuildWatchSubscriptions();
    this.scheduleNextDndExpiryRefresh();
    if (this.snapshot.selectedGuild !== null && this.snapshot.selectedGuild.guildId === guildId) {
      this.snapshot.selectedGuild = null;
      this.snapshot.selectedTextChannel = null;
      if (this.guilds.length > 0) {
        this.selectGuild(this.guilds[0].guildId, true);
        return;
      }
      this.selectFriendsDmPane();
      return;
    }
    this.refreshRailModel();
    this.emitSnapshot();
  }

  private upsertChannelInGuild(guildId: string, ch: GuildChannel): void {
    const chCopy: GuildChannel = copyGuildChannel(ch);
    this.pendingDirectory?.noteChannel(guildId, chCopy.channelId, chCopy);
    const g: GuildSnapshot | null = this.findGuild(guildId);
    if (g === null) {
      return;
    }
    let found: boolean = false;
    for (let i: number = 0; i < g.channels.length; i++) {
      if (g.channels[i].channelId === chCopy.channelId) {
        const prev: GuildChannel = g.channels[i];
        chCopy.unreadCount = prev.unreadCount;
        chCopy.muteUntilMs = prev.muteUntilMs;
        chCopy.followed = prev.followed;
        chCopy.collapsed = prev.collapsed;
        chCopy.lastReadSeq = prev.lastReadSeq;
        if (prev.lastMsgSeq >= chCopy.lastMsgSeq && prev.lastMsgSeq > 0) {
          chCopy.lastMsgSeq = prev.lastMsgSeq;
          chCopy.lastMsgAtMs = prev.lastMsgAtMs;
          chCopy.lastMsgPreview = prev.lastMsgPreview;
        }
        this.pendingDirectory?.notePreferences(guildId, chCopy.channelId, { readSeq: prev.lastReadSeq });
        g.channels[i] = chCopy;
        found = true;
        break;
      }
    }
    if (!found) {
      g.channels.push(chCopy);
    }
    this.syncSelectedGuildFromMaster(guildId);
    if (this.snapshot.selectedTextChannel !== null && this.snapshot.selectedTextChannel.channelId === chCopy.channelId) {
      this.snapshot.selectedTextChannel = copyGuildChannel(chCopy);
    }
    this.scheduleNextDndExpiryRefresh();
    this.refreshChannelTreeModel();
    this.emitSnapshot();
  }

  private removeChannelFromGuild(guildId: string, channelId: string): void {
    this.pendingDirectory?.noteChannel(guildId, channelId, null);
    const g: GuildSnapshot | null = this.findGuild(guildId);
    if (g === null) {
      return;
    }
    const remaining: Array<GuildChannel> = [];
    for (let i: number = 0; i < g.channels.length; i++) {
      if (g.channels[i].channelId !== channelId) {
        remaining.push(g.channels[i]);
      }
    }
    g.channels = remaining;
    this.messagesByChannel.delete(channelId);
    this.channelHistory.forget(channelId);
    const wasActiveVoiceDeleted: boolean =
      this.snapshot.activeVoiceChannelId === channelId ||
      this.pendingVoiceJoinChannelId === channelId;
    if (wasActiveVoiceDeleted) {
      this.leaveActiveVoice(false, 0).catch((err: Object) => {
        CohavoraLogger.debug(LOG_TAG, 'removeChannel.leaveActiveVoice', CohavoraLogger.formatSafeError(err));
      });
    }
    this.syncSelectedGuildFromMaster(guildId);
    this.scheduleNextDndExpiryRefresh();
    if (wasActiveVoiceDeleted && this.snapshot.centerPaneMode === 'voice_stage') {
      this.returnFromVoiceStageToLastTextChannel();
      return;
    }
    if (this.snapshot.selectedTextChannel !== null && this.snapshot.selectedTextChannel.channelId === channelId) {
      this.snapshot.selectedTextChannel = null;
      for (let i: number = 0; i < g.channels.length; i++) {
        if (g.channels[i].kind === 'text') {
          this.selectTextChannel(g.channels[i].channelId);
          return;
        }
      }
    }
    this.refreshChannelTreeModel();
    this.emitSnapshot();
  }

  private syncSelectedGuildFromMaster(guildId: string): void {
    if (this.snapshot.selectedGuild !== null && this.snapshot.selectedGuild.guildId === guildId) {
      const g: GuildSnapshot | null = this.findGuild(guildId);
      if (g !== null) {
        this.snapshot.selectedGuild = copyGuildSnapshot(g);
      }
    }
  }

  private replaceChannelVoiceStates(
    guild: GuildSnapshot,
    channelId: string,
    freshChannelStates: Array<VoiceMemberState>,
    joinedAt: number
  ): void {
    const next: Array<VoiceMemberState> = [];
    const incoming: Map<string, VoiceMemberState> = new Map<string, VoiceMemberState>();
    const departures: Map<string, number> | null = this.pendingPeerDepartures;
    for (let i: number = 0; i < freshChannelStates.length; i++) {
      const member: VoiceMemberState = freshChannelStates[i];
      if (member.userId === this.sessionUserId ||
        (departures !== null && (departures.get(member.userId) ?? -1) < member.joinedAtMs)) {
        incoming.set(member.userId, member);
      }
    }
    for (let i: number = 0; i < guild.voiceStates.length; i++) {
      const existing: VoiceMemberState = guild.voiceStates[i];
      if (existing.userId === this.sessionUserId) continue;
      if (departures === null) {
        next.push(existing);
        continue;
      }
      const listed: VoiceMemberState | undefined = incoming.get(existing.userId);
      if (listed === undefined) {
        if (existing.channelId !== channelId || (joinedAt > 0 && existing.joinedAtMs > joinedAt)) next.push(existing);
      } else if (existing.joinedAtMs > listed.joinedAtMs) {
        incoming.delete(existing.userId);
        next.push(existing);
      }
    }
    incoming.forEach((member: VoiceMemberState) => next.push(copyVoiceMemberState(member)));
    guild.voiceStates = next;
  }

  private updateLocalVoiceMemberFlagsOptimistic(
    selfMuted: boolean,
    selfDeafened: boolean,
    screenSharing: boolean,
    cameraOn: boolean
  ): void {
    const g: GuildSnapshot | null = this.findGuild(this.snapshot.activeVoiceGuildId);
    if (g === null) {
      return;
    }
    for (let i: number = 0; i < g.voiceStates.length; i++) {
      if (g.voiceStates[i].userId === this.sessionUserId) {
        g.voiceStates[i].selfMuted = selfMuted;
        g.voiceStates[i].selfDeafened = selfDeafened;
        g.voiceStates[i].screenSharing = screenSharing;
        g.voiceStates[i].cameraOn = cameraOn;
        break;
      }
    }
    this.syncSelectedGuildFromMaster(g.guildId);
  }

  private applyMuteUntilLocal(guildId: string, channelId: string, muteUntilMs: number): void {
    const g: GuildSnapshot | null = this.findGuild(guildId);
    if (g === null) {
      return;
    }
    if (channelId.length === 0) {
      g.muteUntilMs = muteUntilMs;
    } else {
      for (let i: number = 0; i < g.channels.length; i++) {
        if (g.channels[i].channelId === channelId) {
          g.channels[i].muteUntilMs = muteUntilMs;
          this.pendingDirectory?.notePreferences(guildId, channelId, { muteUntilMs: muteUntilMs });
          break;
        }
      }
    }
    this.syncSelectedGuildFromMaster(guildId);
    this.scheduleNextDndExpiryRefresh();
  }

  private markChannelReadOptimistic(guildId: string, channelId: string, readSeq: number): void {
    const g: GuildSnapshot | null = this.findGuild(guildId);
    if (g === null) {
      return;
    }
    let changed: boolean = false;
    for (let i: number = 0; i < g.channels.length; i++) {
      if (g.channels[i].channelId === channelId) {
        if (readSeq < g.channels[i].lastReadSeq) return;
        if (g.channels[i].unreadCount > 0 && readSeq >= g.channels[i].lastMsgSeq) {
          g.channels[i].unreadCount = 0;
          changed = true;
        }
        if (readSeq > g.channels[i].lastReadSeq) {
          g.channels[i].lastReadSeq = readSeq;
          changed = true;
        }
        break;
      }
    }
    if (changed) {
      let totalUnread: number = 0;
      for (let i: number = 0; i < g.channels.length; i++) {
        totalUnread += Math.max(0, g.channels[i].unreadCount);
      }
      g.unreadCount = totalUnread;
      this.syncSelectedGuildFromMaster(guildId);
      if (readSeq > 0) {
        this.pendingDirectory?.notePreferences(guildId, channelId, { readSeq: readSeq });
        this.httpClient.setGuildPref({
          guildId: guildId,
          channelId: channelId,
          markReadSeq: readSeq
        }).catch(() => {});
      }
    }
  }

  private ingestChannelMessage(rawMsg: ChannelMessage, isNewCreated: boolean = false): void {
    const msg: ChannelMessage = this.normalizeChannelMessageForSelf(rawMsg);
    this.noteChannelMessageChange(msg.channelId, msg.messageId);
    const list: Array<ChannelMessage> = this.messagesByChannel.get(msg.channelId) ?? [];
    const nextList: Array<ChannelMessage> = [];
    let replaced: boolean = false;
    for (let i: number = 0; i < list.length; i++) {
      if (list[i].messageId === msg.messageId) {
        nextList.push(copyChannelMessage(msg));
        replaced = true;
      } else {
        nextList.push(list[i]);
      }
    }
    if (!replaced) {
      nextList.push(copyChannelMessage(msg));
    }
    this.putChannelMessagesBounded(msg.channelId, nextList);

    if (this.overlayMessages.length > 0) {
      let overlayUpdated: boolean = false;
      for (let i: number = this.overlayMessages.length - 1; i >= 0; i--) {
        const row: ChannelMessage = this.overlayMessages[i];
        if (row.channelId !== msg.channelId || row.messageId !== msg.messageId) continue;
        if (msg.deleted || (this.snapshot.textOverlayMode === 'pins' && !msg.pinned)) {
          this.overlayMessages.splice(i, 1);
        } else {
          this.overlayMessages[i] = copyChannelMessage(msg);
        }
        overlayUpdated = true;
      }
      if (overlayUpdated) {
        this.refreshOverlayMessagesModel();
      }
    }

    const isViewingThisChannel: boolean = this.isViewingTextChannel(msg.guildId, msg.channelId);
    const incoming: boolean = isNewCreated && !msg.deleted && msg.senderUserId !== this.sessionUserId;
    const preview: string = msg.deleted
      ? ChannelStrings.tr('ch_msg_deleted_placeholder', this.langCode)
      : `${msg.senderNickname}: ${msg.content}`;
    this.pendingDirectory?.noteMessage(msg.guildId, msg.channelId, {
      seq: msg.seq, text: preview, createdAtMs: msg.createdAtMs
    }, incoming && !isViewingThisChannel);
    const g: GuildSnapshot | null = this.findGuild(msg.guildId);
    if (g !== null) {
      for (let i: number = 0; i < g.channels.length; i++) {
        const channel: GuildChannel = g.channels[i];
        if (channel.channelId !== msg.channelId) continue;
        if (msg.seq >= channel.lastMsgSeq) {
          channel.lastMsgSeq = msg.seq;
          channel.lastMsgPreview = preview;
          channel.lastMsgAtMs = msg.createdAtMs;
        }
        if (incoming && msg.seq > channel.lastReadSeq) {
          const previousUnread: number = channel.unreadCount;
          if (isViewingThisChannel) {
            channel.unreadCount = 0;
            channel.lastReadSeq = msg.seq;
            this.httpClient.setGuildPref({
              guildId: msg.guildId,
              channelId: msg.channelId,
              markReadSeq: msg.seq
            }).catch(() => {});
          } else if (!replaced) {
            channel.unreadCount++;
          }
          g.unreadCount = Math.max(0, g.unreadCount + channel.unreadCount - previousUnread);
        }
        this.pendingDirectory?.notePreferences(msg.guildId, msg.channelId, { readSeq: channel.lastReadSeq });
        break;
      }
      this.syncSelectedGuildFromMaster(g.guildId);
    }

    if (
      this.snapshot.selectedTextChannel !== null &&
      this.snapshot.selectedTextChannel.channelId === msg.channelId
    ) {
      this.refreshTextChannelMessagesModel();
    }
    if (this.snapshot.activeVoiceChannelId === msg.channelId) {
      this.refreshVoiceSideChatModel();
    }
    this.refreshRailModel();
    this.refreshChannelTreeModel();
    this.emitSnapshot();
  }

  private markMessageDeletedInCache(
    channelId: string,
    messageId: string,
    guildIdHint: string = '',
    deletedSeqHint: number = 0
  ): void {
    this.noteChannelMessageChange(channelId, messageId);
    let resolvedGuildId: string = guildIdHint.trim();
    let effectiveDeletedSeq: number = deletedSeqHint > 0 ? deletedSeqHint : 0;
    let highestCachedMsg: ChannelMessage | null = null;

    const list: Array<ChannelMessage> | undefined = this.messagesByChannel.get(channelId);
    if (list !== undefined) {
      for (let i: number = 0; i < list.length; i++) {
        const cur: ChannelMessage = list[i];
        if (cur.messageId === messageId) {
          if (cur.seq > effectiveDeletedSeq) {
            effectiveDeletedSeq = cur.seq;
          }
          if (resolvedGuildId.length === 0 && cur.guildId.trim().length > 0) {
            resolvedGuildId = cur.guildId.trim();
          }
          cur.deleted = true;
          cur.content = '';
        }
        if (highestCachedMsg === null || cur.seq >= highestCachedMsg.seq) {
          highestCachedMsg = cur;
        }
      }
    }

    if (this.overlayMessages.length > 0) {
      let overlayChanged: boolean = false;
      for (let i: number = this.overlayMessages.length - 1; i >= 0; i--) {
        const row: ChannelMessage = this.overlayMessages[i];
        if (row.channelId !== channelId || row.messageId !== messageId) continue;
        effectiveDeletedSeq = Math.max(effectiveDeletedSeq, row.seq);
        this.overlayMessages.splice(i, 1);
        overlayChanged = true;
      }
      if (overlayChanged) {
        this.refreshOverlayMessagesModel();
      }
    }

    let channelPreviewUpdated: boolean = false;
    for (let gIdx: number = 0; gIdx < this.guilds.length; gIdx++) {
      const g: GuildSnapshot = this.guilds[gIdx];
      if (resolvedGuildId.length > 0 && g.guildId !== resolvedGuildId) {
        continue;
      }
      for (let cIdx: number = 0; cIdx < g.channels.length; cIdx++) {
        const ch: GuildChannel = g.channels[cIdx];
        if (ch.channelId !== channelId) {
          continue;
        }
        const isLatestBySeq: boolean =
          effectiveDeletedSeq > 0 && effectiveDeletedSeq >= ch.lastMsgSeq;
        const isLatestByCache: boolean =
          highestCachedMsg !== null &&
          highestCachedMsg.messageId === messageId &&
          (ch.lastMsgSeq <= 0 || highestCachedMsg.seq >= ch.lastMsgSeq);
        if (isLatestBySeq || isLatestByCache) {
          ch.lastMsgPreview = ChannelStrings.tr('ch_msg_deleted_placeholder', this.langCode);
          this.pendingDirectory?.noteMessage(g.guildId, channelId, {
            seq: Math.max(effectiveDeletedSeq, ch.lastMsgSeq), text: ch.lastMsgPreview, createdAtMs: ch.lastMsgAtMs
          }, false);
          this.syncSelectedGuildFromMaster(g.guildId);
          channelPreviewUpdated = true;
        }
        break;
      }
    }

    if (
      this.snapshot.selectedTextChannel !== null &&
      this.snapshot.selectedTextChannel.channelId === channelId
    ) {
      this.refreshTextChannelMessagesModel();
    }
    if (this.snapshot.activeVoiceChannelId === channelId) {
      this.refreshVoiceSideChatModel();
    }
    if (channelPreviewUpdated) {
      this.refreshChannelTreeModel();
    }
    this.emitSnapshot();
  }

  private upsertDmThread(thread: DmThread): void {
    const copy: DmThread = copyDmThread(thread);
    this.pendingDirectory?.noteThread(copy);
    const isCurrentlyOpen: boolean = this.isViewingDm(copy.threadId);
    if (isCurrentlyOpen && this.snapshot.selectedDmThread !== null) {
      copy.lastReadSeq = Math.max(copy.lastReadSeq, this.snapshot.selectedDmThread.lastReadSeq);
      if (copy.lastReadSeq >= copy.lastSeq) copy.unreadCount = 0;
    }
    let replaced: boolean = false;
    for (let i: number = 0; i < this.dmThreads.length; i++) {
      if (this.dmThreads[i].threadId === copy.threadId) {
        this.dmThreads[i] = copy;
        replaced = true;
        break;
      }
    }
    if (!replaced) {
      this.dmThreads.push(copy);
    }
    if (isCurrentlyOpen) {
      this.snapshot.selectedDmThread = copyDmThread(copy);
    }
  }

  private ingestDmMessage(rawMsg: DmMessage): void {
    const msg: DmMessage = this.normalizeDmMessageForSelf(rawMsg);
    this.dmHistory.noteChange(msg.threadId, msg.messageId);
    const list: Array<DmMessage> = this.messagesByDmThread.get(msg.threadId) ?? [];
    const nextList: Array<DmMessage> = [];
    let replaced: boolean = false;
    for (let i: number = 0; i < list.length; i++) {
      if (list[i].messageId === msg.messageId) {
        nextList.push(copyDmMessage(msg));
        replaced = true;
      } else {
        nextList.push(list[i]);
      }
    }
    if (!replaced) {
      nextList.push(copyDmMessage(msg));
    }
    this.putDmMessagesBounded(msg.threadId, nextList);

    if (this.isViewingDm(msg.threadId)) {
      this.refreshDmMessagesModel();
      if (msg.senderUserId !== this.sessionUserId) this.markDmRead(msg.threadId, msg.seq);
    }
    this.refreshRailModel();
    this.refreshFriendsAndDmModels();
    this.emitSnapshot();
  }

  // --- Refresh MVD Models ---

  private refreshAllModels(): void {
    this.refreshRailModel();
    this.refreshFriendsAndDmModels();
    this.refreshChannelTreeModel();
    this.refreshTextChannelMessagesModel();
    this.refreshDmMessagesModel();
    this.refreshVoiceSideChatModel();
    this.refreshMemberRosterModel();
    this.refreshVoiceStageProjection();
  }

  private refreshActiveGuildProjections(): void {
    this.refreshChannelTreeModel();
    this.refreshMemberRosterModel();
    this.refreshVoiceStageProjection();
  }

  private refreshRailModel(): void {
    this.syncActiveMediaBaseUrl();
    let dmUnread: number = 0;
    for (let i: number = 0; i < this.dmThreads.length; i++) {
      dmUnread += Math.max(0, this.dmThreads[i].unreadCount);
    }
    let pendingReqs: number = 0;
    for (let i: number = 0; i < this.directory.friendRequests.length; i++) {
      if (this.directory.friendRequests[i].handleResult === 0) {
        pendingReqs += 1;
      }
    }
    this.guildRailModel.syncRail(
      this.guilds,
      this.snapshot.friendsRailSelected,
      this.snapshot.selectedGuild !== null ? this.snapshot.selectedGuild.guildId : '',
      this.snapshot.activeVoiceGuildId,
      dmUnread + pendingReqs,
      ChannelStrings.tr('ch_rail_friends_dm', this.langCode),
      ChannelStrings.tr('ch_rail_add_server', this.langCode)
    );
  }

  private refreshFriendsAndDmModels(): void {
    this.syncActiveMediaBaseUrl();
    this.dmThreadsModel.syncThreads(
      this.dmThreads,
      this.snapshot.selectedDmThread !== null ? this.snapshot.selectedDmThread.threadId : '',
      this.snapshot.friendsRailSelected ? this.snapshot.sidebarSearchQuery : '',
      this.presence
    );
    this.friendsModel.syncFriendsAndRequests(
      this.directory.friends,
      this.directory.friendRequests,
      this.presence,
      this.snapshot.friendFilter,
      this.snapshot.friendsRailSelected ? this.snapshot.sidebarSearchQuery : '',
      this.snapshot.voiceConnected && this.snapshot.activeVoiceChannelId.length > 0
    );
  }

  private refreshChannelTreeModel(): void {
    const g: GuildSnapshot | null = this.snapshot.selectedGuild !== null
      ? this.findGuild(this.snapshot.selectedGuild.guildId)
      : null;
    const selectedChannelId: string =
      this.snapshot.centerPaneMode === 'voice_stage'
        ? this.snapshot.activeVoiceChannelId
        : (this.snapshot.selectedTextChannel !== null ? this.snapshot.selectedTextChannel.channelId : '');
    this.channelTreeModel.syncGuildTree(
      g,
      this.sessionUserId,
      selectedChannelId,
      this.snapshot.activeVoiceChannelId,
      this.speakingIdentities,
      ChannelStrings.tr('ch_tree_text_section', this.langCode),
      ChannelStrings.tr('ch_tree_voice_section', this.langCode),
      !this.snapshot.friendsRailSelected ? this.snapshot.sidebarSearchQuery : ''
    );
  }

  private canManageSelectedGuildMessages(): boolean {
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    if (g === null) {
      return false;
    }
    return hasGuildPermission(
      g.myPermissions,
      g.ownerUserId === this.sessionUserId,
      GUILD_PERM_MANAGE_MSG
    );
  }

  private refreshTextChannelMessagesModel(): void {
    this.syncActiveMediaBaseUrl();
    const ch: GuildChannel | null = this.snapshot.selectedTextChannel;
    if (ch === null) {
      this.textMessagesModel.syncChannelMessages([], this.sessionUserId, false, '');
      return;
    }
    const msgs: Array<ChannelMessage> = this.messagesByChannel.get(ch.channelId) ?? [];
    this.textMessagesModel.syncChannelMessages(
      msgs,
      this.sessionUserId,
      this.canManageSelectedGuildMessages(),
      this.snapshot.activeVoiceChannelId
    );
  }

  private refreshOverlayMessagesModel(): void {
    this.syncActiveMediaBaseUrl();
    this.overlayMessagesModel.syncChannelMessages(
      this.overlayMessages,
      this.sessionUserId,
      this.canManageSelectedGuildMessages(),
      this.snapshot.activeVoiceChannelId
    );
  }

  private refreshDmMessagesModel(): void {
    this.syncActiveMediaBaseUrl();
    const dm: DmThread | null = this.snapshot.selectedDmThread;
    if (dm === null) {
      this.dmMessagesModel.syncDmMessages([], this.sessionUserId, '');
      return;
    }
    const msgs: Array<DmMessage> = this.messagesByDmThread.get(dm.threadId) ?? [];
    this.dmMessagesModel.syncDmMessages(
      msgs,
      this.sessionUserId,
      this.snapshot.activeVoiceChannelId
    );
  }

  private refreshVoiceSideChatModel(): void {
    this.syncActiveMediaBaseUrl();
    const vChanId: string = this.snapshot.activeVoiceChannelId;
    if (vChanId.length === 0) {
      this.voiceSideChatModel.syncChannelMessages([], this.sessionUserId, false, '');
      return;
    }
    const msgs: Array<ChannelMessage> = this.messagesByChannel.get(vChanId) ?? [];
    this.voiceSideChatModel.syncChannelMessages(
      msgs,
      this.sessionUserId,
      this.canManageSelectedGuildMessages(),
      vChanId
    );
  }

  private refreshMemberRosterModel(): void {
    this.syncActiveMediaBaseUrl();
    const g: GuildSnapshot | null = this.snapshot.selectedGuild;
    if (g === null) {
      this.memberRosterModel.syncRoster(
        [],
        this.langCode,
        (_u: string): number => 100,
        (_u: string): boolean => false
      );
      return;
    }
    const rawMembers: Array<GuildMember> = this.membersByGuild.get(g.guildId) ?? [];
    this.memberRosterModel.syncRoster(
      rawMembers,
      this.langCode,
      (uid: string): number => this.getLocalVolumePercentForUser(uid),
      (uid: string): boolean => this.isUserLocallyMuted(uid)
    );
  }

  private refreshVoiceStageProjection(): void {
    const vGuildId: string = this.snapshot.activeVoiceGuildId;
    const vChanId: string = this.snapshot.activeVoiceChannelId;
    const g: GuildSnapshot | null = vGuildId.length > 0 ? this.findGuild(vGuildId) : null;
    const channelMembers: Array<VoiceMemberState> = [];
    if (g !== null && vChanId.length > 0) {
      for (let i: number = 0; i < g.voiceStates.length; i++) {
        if (g.voiceStates[i].channelId === vChanId) {
          channelMembers.push(copyVoiceMemberState(g.voiceStates[i]));
        }
      }
    }
    if (channelMembers.length === 0 && this.snapshot.voiceConnected && this.sessionUserId.length > 0) {
      channelMembers.push({
        guildId: vGuildId,
        channelId: vChanId,
        userId: this.sessionUserId,
        nickname: this.sessionNickname,
        avatarColor: '#10B981',
        roleBadge: '',
        selfMuted: !this.latestEngineState.micEnabled,
        selfDeafened: this.snapshot.voiceAudioState.selfDeafened,
        serverMuted: false,
        screenSharing: this.snapshot.screenSharingLocal,
        shareTitle: '',
        cameraOn: this.snapshot.cameraOnLocal,
        joinedAtMs: Date.now()
      });
    }

    this.snapshot.stageMemberCount = channelMembers.length;
    this.snapshot.stageHeroPrimary = channelMembers.length > 0 ? channelMembers[0] : null;
    this.snapshot.stageHeroSecondary = channelMembers.length > 1 ? channelMembers[1] : null;

    // Determine whether an active screen share or camera video stream requires NativeVideoXComponent
    let hasStageSurface: boolean = false;
    let stageTargetUid: string = '';
    let stageTrackSid: string = '';
    let stageIsShare: boolean = false;
    let stageIsLocalCam: boolean = false;
    let stageTitle: string = '';

    const mState: MeetingUiState = this.latestEngineState;
    const focusedUid: string = this.stageSelectedFocusUserId.trim();
    if (this.snapshot.voiceConnected && this.snapshot.voiceRoomHandle > 0 && focusedUid.length > 0) {
      // Strictly opt-in (Oopz / Discord / KOOK style): only mount GPU surface for the
      // explicitly watched member; never auto-pull or auto-expand remote streams!
      if (mState.activeShareParticipantId.trim() === focusedUid) {
        hasStageSurface = true;
        stageTargetUid = focusedUid;
        stageTrackSid = mState.activeShareTrackSid;
        stageIsShare = true;
        stageIsLocalCam = false;
        stageTitle = ChannelStrings.fmt(
          'ch_stage_sharing_fmt',
          this.langCode,
          this.resolveVoiceMemberName(channelMembers, focusedUid)
        );
      } else {
        for (let i: number = 0; i < channelMembers.length; i++) {
          if (channelMembers[i].userId === focusedUid && channelMembers[i].screenSharing) {
            hasStageSurface = true;
            stageTargetUid = focusedUid;
            stageTrackSid = '';
            stageIsShare = true;
            stageIsLocalCam = false;
            stageTitle = ChannelStrings.fmt('ch_stage_sharing_fmt', this.langCode, channelMembers[i].nickname);
            break;
          }
        }
      }

      if (!hasStageSurface) {
        let camCandidateId: string = '';
        let camTrackSid: string = '';
        for (let i: number = 0; i < mState.participants.length; i++) {
          if (
            mState.participants[i].identity === focusedUid &&
            mState.participants[i].cameraEnabled
          ) {
            camCandidateId = mState.participants[i].identity;
            camTrackSid = mState.participants[i].cameraTrackSid;
            break;
          }
        }
        if (camCandidateId.length === 0 && focusedUid === this.sessionUserId && mState.cameraEnabled) {
          camCandidateId = this.sessionUserId;
        }
        if (camCandidateId.length > 0) {
          hasStageSurface = true;
          stageTargetUid = camCandidateId;
          stageTrackSid = camTrackSid;
          stageIsShare = false;
          stageIsLocalCam = camCandidateId === this.sessionUserId;
          stageTitle = ChannelStrings.fmt(
            'ch_stage_camera_fmt',
            this.langCode,
            this.resolveVoiceMemberName(channelMembers, camCandidateId)
          );
        } else {
          // Clear focus once member is no longer sharing/camera in presence
          let stillStreaming: boolean = false;
          for (let i: number = 0; i < channelMembers.length; i++) {
            if (channelMembers[i].userId === focusedUid && (channelMembers[i].screenSharing || channelMembers[i].cameraOn)) {
              stillStreaming = true;
              break;
            }
          }
          if (!stillStreaming) {
            this.stageSelectedFocusUserId = '';
          }
        }
      }
    }

    this.snapshot.hasActiveStageVideoOrShare = hasStageSurface;
    this.snapshot.stageVideoParticipantId = stageTargetUid;
    this.snapshot.stageVideoTrackSid = stageTrackSid;
    this.snapshot.stageVideoIsScreenShare = stageIsShare;
    this.snapshot.stageVideoIsLocalCamera = stageIsLocalCam;
    this.snapshot.stageVideoTitle = stageTitle;

    if (this.snapshot.voiceConnected && this.snapshot.voiceRoomHandle > 0) {
      const watchingRemote: boolean =
        stageTargetUid.length > 0 && stageTargetUid !== this.sessionUserId && !stageIsLocalCam;
      const vpSig: string = watchingRemote
        ? `watch:${stageTargetUid}:${stageIsShare ? 'share' : 'cam'}:${stageTrackSid}`
        : 'pure_voice';
      if (vpSig !== this.lastChannelViewportSig) {
        this.lastChannelViewportSig = vpSig;
        if (!watchingRemote) {
          this.meetingEngine.updateViewportPlan(0, 360, 640, '', [], 1, 0, {
            remoteVideoEnabled: false,
            shareParticipantIdentity: '',
            shareTrackSid: ''
          });
        } else {
          this.meetingEngine.updateViewportPlan(
            1,
            1280,
            720,
            stageIsShare ? '' : stageTargetUid,
            [stageTargetUid],
            1,
            0,
            {
              remoteVideoEnabled: true,
              windowVisible: true,
              shareParticipantIdentity: stageIsShare ? stageTargetUid : '',
              shareTrackSid: stageIsShare ? stageTrackSid : ''
            }
          );
        }
      }
    } else {
      this.lastChannelViewportSig = '';
    }

    this.voiceStageMembersModel.syncStageMembers(
      channelMembers,
      this.sessionUserId,
      this.speakingIdentities,
      stageTargetUid.length > 0 ? stageTargetUid : this.stageSelectedFocusUserId,
      (uid: string): number => this.getLocalVolumePercentForUser(uid),
      (uid: string): boolean => this.isUserLocallyMuted(uid)
    );
    this.drawerMembersModel.syncStageMembers(
      channelMembers,
      this.sessionUserId,
      this.speakingIdentities,
      stageTargetUid.length > 0 ? stageTargetUid : this.stageSelectedFocusUserId,
      (uid: string): number => this.getLocalVolumePercentForUser(uid),
      (uid: string): boolean => this.isUserLocallyMuted(uid)
    );
  }

  private resolveVoiceMemberName(members: Array<VoiceMemberState>, userId: string): string {
    for (let i: number = 0; i < members.length; i++) {
      if (members[i].userId === userId && members[i].nickname.trim().length > 0) {
        return members[i].nickname;
      }
    }
    if (userId === this.sessionUserId) {
      return this.sessionNickname;
    }
    return userId;
  }

  private emitSnapshot(): void {
    const cur: ChannelWorkspaceUiSnapshot = this.snapshot;
    const emitted: ChannelWorkspaceUiSnapshot = {
      loading: cur.loading,
      friendsRailSelected: cur.friendsRailSelected,
      selectedGuild: cur.selectedGuild,
      selectedTextChannel: cur.selectedTextChannel,
      centerPaneMode: cur.centerPaneMode,
      compactShowSidebar: cur.compactShowSidebar,
      friendFilter: cur.friendFilter,
      showAddFriendBar: cur.showAddFriendBar,
      sidebarSearchQuery: cur.sidebarSearchQuery,
      selectedDmThread: cur.selectedDmThread,
      activeVoiceGuildId: cur.activeVoiceGuildId,
      activeVoiceGuildName: cur.activeVoiceGuildName,
      activeVoiceChannelId: cur.activeVoiceChannelId,
      activeVoiceChannelName: cur.activeVoiceChannelName,
      voiceConnecting: cur.voiceConnecting,
      voiceConnected: cur.voiceConnected,
      voiceRoomHandle: cur.voiceRoomHandle,
      voiceAudioState: {
        selfMuted: cur.voiceAudioState.selfMuted,
        selfDeafened: cur.voiceAudioState.selfDeafened,
        preDeafenMuted: cur.voiceAudioState.preDeafenMuted
      },
      pushToTalkMode: cur.pushToTalkMode,
      pttTransmitting: cur.pttTransmitting,
      aiDenoiseActive: cur.aiDenoiseActive,
      statusFloatVisible: cur.statusFloatVisible,
      linkDetailsOpen: cur.linkDetailsOpen,
      screenSharingLocal: cur.screenSharingLocal,
      cameraOnLocal: cur.cameraOnLocal,
      recordingActive: cur.recordingActive,
      activeAudioRouteLabel: cur.activeAudioRouteLabel,
      qosSnapshot: cur.qosSnapshot,
      lastTextChannelId: cur.lastTextChannelId,
      lastTextChannelName: cur.lastTextChannelName,
      rosterVisible: cur.rosterVisible,
      voiceSideChatVisible: cur.voiceSideChatVisible,
      voiceAllMembersOpen: cur.voiceAllMembersOpen,
      stageHeroPrimary: cur.stageHeroPrimary,
      stageHeroSecondary: cur.stageHeroSecondary,
      hasActiveStageVideoOrShare: cur.hasActiveStageVideoOrShare,
      stageVideoParticipantId: cur.stageVideoParticipantId,
      stageVideoTrackSid: cur.stageVideoTrackSid,
      stageVideoIsScreenShare: cur.stageVideoIsScreenShare,
      stageVideoIsLocalCamera: cur.stageVideoIsLocalCamera,
      stageVideoTitle: cur.stageVideoTitle,
      stageMemberCount: cur.stageMemberCount,
      replyDraft: cur.replyDraft,
      textOverlayMode: cur.textOverlayMode,
      textSearchKeyword: cur.textSearchKeyword,
      textOverlayLoading: cur.textOverlayLoading,
      dndSheetOpen: cur.dndSheetOpen,
      dndTargetGuildId: cur.dndTargetGuildId,
      dndTargetChannelId: cur.dndTargetChannelId,
      dndTargetTitle: cur.dndTargetTitle,
      dndCurrentlyMuted: cur.dndCurrentlyMuted,
      dndIsChannelTarget: cur.dndIsChannelTarget,
      dndChannelFollowed: cur.dndChannelFollowed,
      dndCanEditChannel: cur.dndCanEditChannel,
      memberMenuOpen: cur.memberMenuOpen,
      memberMenuTarget: cur.memberMenuTarget,
      memberMenuVoiceChannelId: cur.memberMenuVoiceChannelId,
      memberMenuVolumePct: cur.memberMenuVolumePct,
      memberMenuLinearGainText: cur.memberMenuLinearGainText,
      memberMenuLocallyMuted: cur.memberMenuLocallyMuted,
      memberMenuCanManageRoles: cur.memberMenuCanManageRoles,
      memberMenuCanKickVoice: cur.memberMenuCanKickVoice,
      wizardOpen: cur.wizardOpen,
      wizardTab: cur.wizardTab,
      selectedTemplate: cur.selectedTemplate,
      wizardBusy: cur.wizardBusy,
      wizardError: cur.wizardError,
      channelEditorOpen: cur.channelEditorOpen,
      channelEditorIsEdit: cur.channelEditorIsEdit,
      channelEditorChannelId: cur.channelEditorChannelId,
      channelEditorKind: cur.channelEditorKind,
      channelEditorInitialName: cur.channelEditorInitialName,
      channelEditorInitialTopic: cur.channelEditorInitialTopic,
      channelEditorInitialLimit: cur.channelEditorInitialLimit,
      channelEditorInitialBitrate: cur.channelEditorInitialBitrate,
      channelEditorBusy: cur.channelEditorBusy,
      quickSwitcherOpen: cur.quickSwitcherOpen
    };
    this.snapshot = emitted;
    for (let i: number = 0; i < this.listeners.length; i++) {
      this.listeners[i](emitted);
    }
  }
}
