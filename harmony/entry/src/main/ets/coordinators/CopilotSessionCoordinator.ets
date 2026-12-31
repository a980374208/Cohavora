// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { http } from '@kit.NetworkKit';
import {
  AiAgentProfile,
  AiCaptionDisplayMode,
  AiChatMode,
  AiKeyEndpointMismatch,
  AiKeyEndpointMismatchSeverity,
  AiProtocolDialect,
  AiSecretStoragePolicy,
  AiSpeechProfile,
  AiSpeechSourceMode,
  AppearanceMode,
  AppLocale,
  AppStrings,
  AuthSession,
  CallType,
  ContactUser,
  CopilotContextChipKind,
  CopilotFollowupUi,
  CopilotConversationUiState,
  CopilotImageAttachment,
  CopilotMessageUi,
  CopilotProbeResultUi,
  CopilotSlashCommand,
  FriendRequestItem,
  GroupInfo,
  MeetingMinutesSource,
  MeetingUiState,
  ParticipantRole,
  SavedMeetingMinutesItem,
  TranscriptSegment,
  UserProfile,
  UserSettings,
  VideoCodecPreference,
  VideoEncoderMode,
  VoiceInputPhase,
  VoiceInputTarget,
  VoiceInputUiState,
  cloneAiAgentProfile,
  cloneAiSpeechProfile,
  copyUserSettings,
  createDefaultAiAgentProfile,
  createDefaultAiSpeechProfile,
  normalizeVideoCodecPreference,
  panelOpacityDeltaFromPercent,
  parseCallTypeWire,
  resolveSpeechProfileForRuntime
} from 'core_model';
import { CohavoraLogger } from 'core_kernel';
import {
  AiSecretStore,
  AiSessionHistoryStore,
  PersistedCopilotHistory,
  PersistedCopilotSession as StorageCopilotSession,
  removeChatProfileAndCleanRefs
} from 'core_storage';
import { JsonFieldReader, OpenMeetingEndpoints, OpenMeetingHttpClient } from 'core_network';
import {
  AiImageAttachmentProcessor,
  AiMeetingMinutes,
  AiModelCatalogClient,
  AiModelListResult,
  AiStreamingTransport,
  AssistantHostExecutor,
  AssistantMediaDeviceEntry,
  AssistantMediaDeviceSummary,
  AssistantStateSnapshot,
  AssistantVoiceInputController,
  AudioRouteKind,
  MeetingAssistantSession,
  MeetingMinutesHistoryStore,
  MeetingRoomEngine,
  ModerationCommandType,
  OhosFileExporter,
  PersistedCopilotSession as MediaCopilotSession,
  PersistedCopilotState,
  StreamCancelHandle,
  StructuredMeetingMinutes,
  detectKeyEndpointMismatch
} from 'core_media';
import { ShareProtectionOptions, copyShareProtectionOptions } from 'feature_share';
import {
  AiSettingsProfileScope,
  AiSettingsSubTab,
  SettingsNavRequest,
  SettingsPage,
  activeChatProfile,
  activeSpeechProfile,
  createIdleCopilotProbeResult,
  effectiveChatProfiles,
  effectiveSpeechProfiles
} from 'feature_settings';

const LOG_TAG: string = 'CopilotSessionCoord';
const AUTO_MINUTES_DEBOUNCE_MS: number = 500;

interface AutoMinutesRequest {
  handle: StreamCancelHandle;
  scope: string;
  meetingId: string;
  finalSnapshot: boolean;
  pendingMeetingId: string;
}

export interface CopilotStatePatch {
  copilotMessages?: Array<CopilotMessageUi>;
  copilotBusy?: boolean;
  copilotConversationState?: CopilotConversationUiState;
  copilotEndpointConfigured?: boolean;
  copilotProfileSummary?: string;
  copilotPendingImages?: Array<CopilotImageAttachment>;
  voiceInputState?: VoiceInputUiState;
  hasChatSecret?: boolean;
  hasSpeechSecret?: boolean;
  savedChatKeyMismatch?: AiKeyEndpointMismatch | null;
  chatProbeResult?: CopilotProbeResultUi;
  speechProbeResult?: CopilotProbeResultUi;
  minutesGenerating?: boolean;
  minutesErrorText?: string;
  minutesSourceLabel?: string;
  savedMinutesList?: Array<SavedMeetingMinutesItem>;
  statusBannerText?: string;
  activeTab?: string;
  resetRouteToNone?: boolean;
  settingsNavRequest?: SettingsNavRequest | null;
  settingsInSubPage?: boolean;
  incrementSettingsResetNonce?: boolean;
  incrementReopenLobbyNonce?: boolean;
  incrementReopenMeetingNonce?: boolean;
}

export interface CopilotSessionHost {
  getSession(): AuthSession | null;
  getProfile(): UserProfile | null;
  getSettings(): UserSettings;
  isInMeeting(): boolean;
  getMeetingState(): MeetingUiState;
  getCopilotPendingImages(): Array<CopilotImageAttachment>;
  getMinutesGenerating(): boolean;
  getShareOptions(): ShareProtectionOptions;
  patchCopilotState(patch: CopilotStatePatch): void;
  runSnapshotBatch(fn: () => void): void;
  updateSettings(next: UserSettings): Promise<void>;
  updateShareOptions(next: ShareProtectionOptions): void;
  openWhiteboardRoute(): void;
  leaveOrEndMeeting(endAll: boolean): Promise<void>;
  refreshCatalogForCopilot(): Promise<void>;
  transferMeetingHost(targetUserId: string): Promise<void>;
  removeMeetingParticipant(targetUserId: string): Promise<void>;
  getDirectoryFriends(): Array<ContactUser>;
  getDirectoryGroups(): Array<GroupInfo>;
  resolveDirectoryDisplayName(userId: string): string;
  sendFriendRequest(targetAccountOrId: string, remark: string): Promise<void>;
  respondFriendRequest(requestId: string, accept: boolean): Promise<void>;
  toggleStarredContact(userId: string, starred: boolean): Promise<void>;
  updateContactBlocked(userId: string, blocked: boolean): Promise<void>;
  updateContactRemark(userId: string, remark: string): Promise<void>;
  updateContactGroups(userId: string, groupIds: Array<string>): Promise<void>;
  removeContactRelation(userId: string): Promise<void>;
  manageContactGroup(action: string, groupId: string, name: string, sortOrder: number): Promise<void>;
  searchRemoteDirectory(query: string): Promise<Array<ContactUser>>;
  getDirectoryFriendRequests(): Array<FriendRequestItem>;
  updateUserProfile(nickname: string, email: string, phone: string, signature: string): Promise<boolean>;
  inviteContactToCurrentMeeting(targetUserId: string, mediaType: string): Promise<boolean>;
  startDirectCall(targetUserId: string, targetName: string, callType: CallType): Promise<boolean>;
  triggerUpdateAction(): void;
  cancelUpdateDownload(): void;
  getAssistantExecutor(): AssistantHostExecutor;
  buildQuickPromptHints(isZh: boolean, inMeeting: boolean): Array<string>;
  buildDefaultProfileName(isZh: boolean, scope: AiSettingsProfileScope, index: number): string;
}

export class CopilotSessionCoordinator {
  private readonly context: common.UIAbilityContext;
  private readonly aiSecretStore: AiSecretStore;
  private readonly aiHistoryStore: AiSessionHistoryStore;
  private readonly httpClient: OpenMeetingHttpClient;
  private readonly meetingEngine: MeetingRoomEngine;
  private readonly host: CopilotSessionHost;

  private readonly assistantSession: MeetingAssistantSession = new MeetingAssistantSession();
  private readonly minutesHistoryStore: MeetingMinutesHistoryStore = new MeetingMinutesHistoryStore();
  private readonly voiceInputController: AssistantVoiceInputController;

  private voiceInputUnsub: (() => void) | null = null;
  private transcriptUnsub: (() => void) | null = null;
  private historySaveTimerId: number = -1;
  private callerBeforeAiSettings: 'lobby' | 'meeting' | null = null;
  private imageDraftRevision: number = 0;
  private autoMinutesDebounceTimerId: number = -1;
  private autoMinutesTimerRevision: number = 0;
  private autoMinutesRequest: AutoMinutesRequest | null = null;
  private readonly backgroundFinalMinutes: Set<AutoMinutesRequest> = new Set<AutoMinutesRequest>();
  private lastAutoMinutesChatCount: number = 0;
  private lastAutoMinutesTranscriptSig: string = '';
  private lastAutoMinutesMeetingId: string = '';

  private activeChatProbeReq: http.HttpRequest | null = null;
  private activeSpeechProbeReq: http.HttpRequest | null = null;
  private chatProbeEpoch: number = 0;
  private speechProbeEpoch: number = 0;

  private cachedSlashLang: string = '';
  private cachedSlashLobby: Array<CopilotSlashCommand> = [];
  private cachedSlashMeeting: Array<CopilotSlashCommand> = [];
  private cachedHintsLang: string = '';
  private cachedHintsLobby: Array<string> = [];
  private cachedHintsMeeting: Array<string> = [];

  constructor(
    context: common.UIAbilityContext,
    aiSecretStore: AiSecretStore,
    aiHistoryStore: AiSessionHistoryStore,
    httpClient: OpenMeetingHttpClient,
    meetingEngine: MeetingRoomEngine,
    host: CopilotSessionHost
  ) {
    this.context = context;
    this.aiSecretStore = aiSecretStore;
    this.aiHistoryStore = aiHistoryStore;
    this.httpClient = httpClient;
    this.meetingEngine = meetingEngine;
    this.host = host;

    this.voiceInputController = new AssistantVoiceInputController(
      context,
      (tap: ((pcm16k: ArrayBuffer) => void) | null) => {
        this.meetingEngine.setVoiceInputPcmTap(tap);
      }
    );
  }

  public bindListeners(): void {
    this.voiceInputUnsub = this.voiceInputController.subscribe((st: VoiceInputUiState) => {
      this.host.patchCopilotState({ voiceInputState: st });
    });
    let draftSessionId: string = '';
    this.assistantSession.setStateListener((snap: AssistantStateSnapshot) => {
      const activeId: string = snap.conversationState.activeSessionId;
      if (draftSessionId.length > 0 && activeId !== draftSessionId) {
        this.clearPendingCopilotImages();
      }
      draftSessionId = activeId;
      this.host.patchCopilotState({
        copilotMessages: snap.messages,
        copilotBusy: snap.busy,
        copilotConversationState: snap.conversationState
      });
    });
    this.assistantSession.setPersistenceListener((_state: PersistedCopilotState) => {
      this.scheduleAiHistorySave();
    });
    this.transcriptUnsub = this.meetingEngine.addTranscriptListener((segments: Array<TranscriptSegment>) => {
      this.handleTranscriptSegmentsForAutoMinutes(segments);
    });
  }

  private currentMinutesScopeKey(): string {
    const sess: AuthSession | null = this.host.getSession();
    if (sess === null || sess.userId.trim().length === 0) {
      return 'guest';
    }
    return `${sess.serverBaseUrl.trim().toLowerCase()}_${sess.userId.trim()}`;
  }

  public loadInitialSavedMinutes(): Array<SavedMeetingMinutesItem> {
    const allowEncrypted: boolean = this.host.getSettings().persistEncryptedMeetingHistory;
    return this.minutesHistoryStore.load(
      this.context.filesDir,
      this.currentMinutesScopeKey(),
      allowEncrypted
    );
  }

  public async loadInitialSavedMinutesAsync(): Promise<Array<SavedMeetingMinutesItem>> {
    const allowEncrypted: boolean = this.host.getSettings().persistEncryptedMeetingHistory;
    return this.minutesHistoryStore.loadAsync(
      this.context.filesDir,
      this.currentMinutesScopeKey(),
      allowEncrypted
    );
  }

  public clearSavedMinutesMemory(): void {
    this.minutesHistoryStore.clearInMemory();
  }

  public clearCallerBeforeAiSettings(): void {
    this.callerBeforeAiSettings = null;
  }

  public getAssistantSession(): MeetingAssistantSession {
    return this.assistantSession;
  }

  public isE2eeContextAuthorized(): boolean {
    return this.assistantSession.isE2eeContextAuthorized();
  }

  public setE2eeAuthorized(authorized: boolean): void {
    this.assistantSession.setE2eeAuthorized(authorized);
  }

  public setChatMode(mode: AiChatMode): void {
    this.assistantSession.setChatMode(mode);
  }

  public resetForMeetingChange(): void {
    this.assistantSession.resetForMeetingChange();
  }

  public onAppBackgrounded(): void {
    this.voiceInputController.onAppBackgrounded();
  }

  public cancelVoiceInputQuietly(): void {
    this.voiceInputController.cancel().catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'voiceInput.cancel', err);
    });
  }

  public clearTimers(): void {
    if (this.historySaveTimerId >= 0) {
      clearTimeout(this.historySaveTimerId);
      this.historySaveTimerId = -1;
    }
    this.clearAutoMinutesDebounce();
  }

  public destroy(): void {
    this.imageDraftRevision++;
    this.flushAiHistoryNow();
    this.clearTimers();
    this.cancelAiMeetingMinutes();
    if (this.transcriptUnsub !== null) {
      this.transcriptUnsub();
      this.transcriptUnsub = null;
    }
    if (this.voiceInputUnsub !== null) {
      this.voiceInputUnsub();
      this.voiceInputUnsub = null;
    }
    this.voiceInputController.release().catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'voiceInput.release', err);
    });
    this.abortPendingProbes();
  }

  private resolveAiHistoryScopeKey(): string {
    const sess: AuthSession | null = this.host.getSession();
    if (sess === null) {
      return AiSessionHistoryStore.resolveScopeKey('', '');
    }
    return AiSessionHistoryStore.resolveScopeKey(sess.serverBaseUrl, sess.userId);
  }

  private resolveAiSecretScopeKey(): string {
    const sess: AuthSession | null = this.host.getSession();
    if (sess === null) {
      return '';
    }
    return this.resolveAiHistoryScopeKey();
  }

  private scopedChatStorageKey(profileId: string): string {
    return AiSecretStore.scopedChatKey(this.resolveAiSecretScopeKey(), profileId);
  }

  private scopedSpeechStorageKey(profileId: string): string {
    return AiSecretStore.scopedSpeechKey(this.resolveAiSecretScopeKey(), profileId);
  }

  private formatProtocolDisplayLabel(protocol: AiProtocolDialect): string {
    switch (protocol) {
      case AiProtocolDialect.OPENAI_RESPONSES_SSE:
        return 'OpenAI Responses';
      case AiProtocolDialect.ANTHROPIC_MESSAGES_SSE:
        return 'Anthropic';
      case AiProtocolDialect.GEMINI_SSE:
        return 'Gemini';
      default:
        return 'OpenAI Chat';
    }
  }

  private buildCopilotProfileSummary(profile: AiAgentProfile): string {
    const profName: string = profile.name.trim().length > 0 ? profile.name.trim() : 'AI';
    const modelName: string = profile.model.trim().length > 0 ? profile.model.trim() : '-';
    const proto: string = this.formatProtocolDisplayLabel(profile.protocol);
    return `${profName} · ${modelName} · ${proto}`;
  }

  public async preloadProfileSecrets(settings: UserSettings): Promise<void> {
    const keys: Array<string> = [];
    const policies: Map<string, AiSecretStoragePolicy> = new Map<string, AiSecretStoragePolicy>();
    const chatList: Array<AiAgentProfile> = effectiveChatProfiles(settings);
    for (let i: number = 0; i < chatList.length; i++) {
      const keyName: string = this.scopedChatStorageKey(chatList[i].id);
      keys.push(keyName);
      policies.set(keyName, chatList[i].secretPolicy);
    }
    const speechList: Array<AiSpeechProfile> = effectiveSpeechProfiles(settings);
    for (let i: number = 0; i < speechList.length; i++) {
      const keyName: string = this.scopedSpeechStorageKey(speechList[i].id);
      keys.push(keyName);
      policies.set(keyName, speechList[i].secretPolicy);
    }
    await this.aiSecretStore.preloadSecrets(keys, policies);
  }

  public clearMemoryOnlyProfileSecrets(): void {
    const keysOnlyMemory: Array<string> = [];
    const s: UserSettings = this.host.getSettings();
    const chatList: Array<AiAgentProfile> = effectiveChatProfiles(s);
    for (let i: number = 0; i < chatList.length; i++) {
      if (chatList[i].secretPolicy === AiSecretStoragePolicy.MEMORY_ONLY) {
        keysOnlyMemory.push(this.scopedChatStorageKey(chatList[i].id));
      }
    }
    const speechList: Array<AiSpeechProfile> = effectiveSpeechProfiles(s);
    for (let i: number = 0; i < speechList.length; i++) {
      if (speechList[i].secretPolicy === AiSecretStoragePolicy.MEMORY_ONLY) {
        keysOnlyMemory.push(this.scopedSpeechStorageKey(speechList[i].id));
      }
    }
    this.aiSecretStore.clearMemorySecrets(keysOnlyMemory);
  }

  private resolveChatSecretForProfile(_settings: UserSettings, profile: AiAgentProfile): string {
    return this.aiSecretStore.getCachedSecret(this.scopedChatStorageKey(profile.id)).trim();
  }

  private resolveSpeechSecretForProfile(_settings: UserSettings, profile: AiSpeechProfile): string {
    return this.aiSecretStore.getCachedSecret(this.scopedSpeechStorageKey(profile.id)).trim();
  }

  private resolveTranslationSecret(
    settings: UserSettings,
    activeChat: AiAgentProfile,
    activeChatSecret: string
  ): string {
    const transId: string = (settings.translationProfileId ?? '').trim();
    if (transId.length === 0 || transId === activeChat.id) {
      return activeChatSecret;
    }
    const list: Array<AiAgentProfile> = effectiveChatProfiles(settings);
    for (let i: number = 0; i < list.length; i++) {
      if (list[i].id === transId) {
        return this.resolveChatSecretForProfile(settings, list[i]);
      }
    }
    return activeChatSecret;
  }

  public syncSecretAndEngineSettings(settings: UserSettings): void {
    const activeChat: AiAgentProfile = activeChatProfile(settings);
    const activeSpeech: AiSpeechProfile = activeSpeechProfile(settings);
    const chatSecret: string = this.resolveChatSecretForProfile(settings, activeChat);
    const speechSecret: string = this.resolveSpeechSecretForProfile(settings, activeSpeech);
    const transSecret: string = this.resolveTranslationSecret(settings, activeChat, chatSecret);

    this.meetingEngine.applySettings(settings, chatSecret, speechSecret, transSecret);

    const hasChat: boolean = chatSecret.length > 0;
    const hasSpeech: boolean = settings.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT
      ? hasChat
      : speechSecret.length > 0;
    const configured: boolean = AiStreamingTransport.isValidProfileConfig(activeChat, chatSecret);
    const summary: string = configured ? this.buildCopilotProfileSummary(activeChat) : '';
    let mismatch: AiKeyEndpointMismatch | null = null;
    if (chatSecret.length > 0) {
      const detected: AiKeyEndpointMismatch = detectKeyEndpointMismatch(activeChat.endpointUrl, chatSecret);
      if (detected.severity !== AiKeyEndpointMismatchSeverity.NONE) {
        mismatch = detected;
      }
    }
    this.host.patchCopilotState({
      hasChatSecret: hasChat,
      hasSpeechSecret: hasSpeech,
      copilotEndpointConfigured: configured,
      copilotProfileSummary: summary,
      savedChatKeyMismatch: mismatch
    });
  }

  public loadAiHistoryForCurrentAccount(): void {
    this.clearPendingCopilotImages();
    if (this.historySaveTimerId >= 0) {
      clearTimeout(this.historySaveTimerId);
      this.historySaveTimerId = -1;
    }
    const loaded: PersistedCopilotHistory = activeChatProfile(this.host.getSettings()).persistHistory
      ? this.aiHistoryStore.load(this.resolveAiHistoryScopeKey())
      : { activeSessionId: '', sessions: [] };
    const mappedSessions: Array<MediaCopilotSession> = [];
    for (let i: number = 0; i < loaded.sessions.length; i++) {
      const item: StorageCopilotSession = loaded.sessions[i];
      const sessItem: MediaCopilotSession = {
        id: item.id,
        title: item.title,
        updatedAtMs: item.updatedAtMs,
        messages: item.messages
      };
      mappedSessions.push(sessItem);
    }
    const state: PersistedCopilotState = {
      activeSessionId: loaded.activeSessionId,
      sessions: mappedSessions
    };
    this.host.runSnapshotBatch(() => {
      this.assistantSession.restorePersistedState(state);
      this.assistantSession.setChatMode(this.host.getSettings().aiChatMode);
    });
  }

  private scheduleAiHistorySave(): void {
    const activeChat: AiAgentProfile = activeChatProfile(this.host.getSettings());
    if (!activeChat.persistHistory) {
      if (this.historySaveTimerId >= 0) {
        clearTimeout(this.historySaveTimerId);
        this.historySaveTimerId = -1;
      }
      return;
    }
    if (this.historySaveTimerId >= 0) {
      clearTimeout(this.historySaveTimerId);
    }
    this.historySaveTimerId = setTimeout(() => {
      this.historySaveTimerId = -1;
      this.flushAiHistoryNow();
    }, 350);
  }

  public flushAiHistoryNow(): void {
    if (this.historySaveTimerId >= 0) {
      clearTimeout(this.historySaveTimerId);
      this.historySaveTimerId = -1;
    }
    const activeChat: AiAgentProfile = activeChatProfile(this.host.getSettings());
    if (!activeChat.persistHistory) {
      return;
    }
    const exported: PersistedCopilotState = this.assistantSession.exportPersistedState();
    const mappedSessions: Array<StorageCopilotSession> = [];
    for (let i: number = 0; i < exported.sessions.length; i++) {
      const item: MediaCopilotSession = exported.sessions[i];
      const sessItem: StorageCopilotSession = {
        id: item.id,
        title: item.title,
        updatedAtMs: item.updatedAtMs,
        messages: item.messages
      };
      mappedSessions.push(sessItem);
    }
    const historyData: PersistedCopilotHistory = {
      activeSessionId: exported.activeSessionId,
      sessions: mappedSessions
    };
    const savedOk: boolean = this.aiHistoryStore.save(this.resolveAiHistoryScopeKey(), historyData);
    if (!savedOk) {
      CohavoraLogger.error(LOG_TAG, 'flushAiHistoryNow', 'AiSessionHistoryStore.save failed');
      this.host.patchCopilotState({ statusBannerText: AppStrings.get('storage_ai_history_save_failed') });
    }
  }

  private abortPendingProbes(): void {
    if (this.activeChatProbeReq !== null) {
      try {
        this.activeChatProbeReq.destroy();
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'abortChatProbe', CohavoraLogger.formatSafeError(err as Object));
      }
      this.activeChatProbeReq = null;
    }
    if (this.activeSpeechProbeReq !== null) {
      try {
        this.activeSpeechProbeReq.destroy();
      } catch (err2) {
        CohavoraLogger.debug(LOG_TAG, 'abortSpeechProbe', CohavoraLogger.formatSafeError(err2 as Object));
      }
      this.activeSpeechProbeReq = null;
    }
  }

  public async fetchAiModels(endpoint: string, apiKey: string): Promise<string[]> {
    const cleanEp: string = endpoint.trim();
    if (cleanEp.length === 0) {
      return ['gpt-4o-mini'];
    }
    const s: UserSettings = this.host.getSettings();
    const chatList: Array<AiAgentProfile> = effectiveChatProfiles(s);
    let matchedProfile: AiAgentProfile = activeChatProfile(s);
    for (let i: number = 0; i < chatList.length; i++) {
      if (chatList[i].endpointUrl.trim() === cleanEp) {
        matchedProfile = chatList[i];
        break;
      }
    }
    const resolvedKey: string = apiKey.trim().length > 0
      ? apiKey.trim()
      : this.resolveChatSecretForProfile(s, matchedProfile);
    try {
      const handle = AiModelCatalogClient.fetchModels(
        cleanEp,
        resolvedKey,
        matchedProfile.protocol,
        matchedProfile.customHeaders,
        matchedProfile.connectTimeoutMs,
        matchedProfile.idleTimeoutMs
      );
      const res: AiModelListResult = await handle.promise;
      if (res.models.length > 0) {
        return res.models;
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'fetchAiModels', err as Object);
    }
    return ['gpt-4o-mini'];
  }

  public async saveProfileSecret(
    scope: AiSettingsProfileScope,
    profileId: string,
    secret: string,
    policy: AiSecretStoragePolicy
  ): Promise<void> {
    const cleanId: string = profileId.trim();
    const cleanSecret: string = secret.trim();
    const keyName: string = scope === 'chat'
      ? this.scopedChatStorageKey(cleanId)
      : this.scopedSpeechStorageKey(cleanId);
    let saveFailed: boolean = false;
    try {
      await this.aiSecretStore.setSecret(keyName, cleanSecret, policy);
    } catch (err) {
      saveFailed = true;
      CohavoraLogger.warn(LOG_TAG, 'saveProfileSecret', err as Object);
    }
    this.host.runSnapshotBatch(() => {
      if (saveFailed) {
        this.host.patchCopilotState({ statusBannerText: AppStrings.get('storage_credential_save_failed') });
      }
      this.syncSecretAndEngineSettings(this.host.getSettings());
    });
  }

  public async clearProfileSecret(scope: AiSettingsProfileScope, profileId: string): Promise<void> {
    const cleanId: string = profileId.trim();
    const keyName: string = scope === 'chat'
      ? this.scopedChatStorageKey(cleanId)
      : this.scopedSpeechStorageKey(cleanId);
    try {
      await this.aiSecretStore.deleteSecret(keyName);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'clearProfileSecret', err as Object);
    }

    const cur: UserSettings = this.host.getSettings();
    if (scope === 'chat' && activeChatProfile(cur).id === cleanId && cur.assistantApiKey.length > 0) {
      const next: UserSettings = copyUserSettings(cur);
      next.assistantApiKey = '';
      await this.host.updateSettings(next);
      return;
    }
    if (scope === 'speech' && activeSpeechProfile(cur).id === cleanId && cur.whisperFallbackApiKey.length > 0) {
      const next: UserSettings = copyUserSettings(cur);
      next.whisperFallbackApiKey = '';
      await this.host.updateSettings(next);
      return;
    }
    this.syncSecretAndEngineSettings(this.host.getSettings());
  }

  public async changeSecretPolicy(
    scope: AiSettingsProfileScope,
    profileId: string,
    policy: AiSecretStoragePolicy
  ): Promise<void> {
    const cleanId: string = profileId.trim();
    const next: UserSettings = copyUserSettings(this.host.getSettings());
    let oldPolicy: AiSecretStoragePolicy = AiSecretStoragePolicy.ENCRYPTED_STORE;
    if (scope === 'chat') {
      const list: Array<AiAgentProfile> = effectiveChatProfiles(next);
      for (let i: number = 0; i < list.length; i++) {
        if (list[i].id === cleanId) {
          oldPolicy = list[i].secretPolicy;
          list[i].secretPolicy = policy;
          break;
        }
      }
      next.aiProfiles = list;
      if (activeChatProfile(next).id === cleanId && policy === AiSecretStoragePolicy.MEMORY_ONLY) {
        next.assistantApiKey = '';
      }
    } else {
      const list: Array<AiSpeechProfile> = effectiveSpeechProfiles(next);
      for (let i: number = 0; i < list.length; i++) {
        if (list[i].id === cleanId) {
          oldPolicy = list[i].secretPolicy;
          list[i].secretPolicy = policy;
          break;
        }
      }
      next.aiSpeechProfiles = list;
      if (activeSpeechProfile(next).id === cleanId && policy === AiSecretStoragePolicy.MEMORY_ONLY) {
        next.whisperFallbackApiKey = '';
      }
    }
    const keyName: string = scope === 'chat'
      ? this.scopedChatStorageKey(cleanId)
      : this.scopedSpeechStorageKey(cleanId);
    try {
      await this.aiSecretStore.migratePolicy(keyName, oldPolicy, policy);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'changeSecretPolicy.migrate', err as Object);
    }
    await this.host.updateSettings(next);
  }

  public async selectProfile(scope: AiSettingsProfileScope, id: string): Promise<void> {
    const cleanId: string = id.trim();
    if (cleanId.length === 0) {
      return;
    }
    const next: UserSettings = copyUserSettings(this.host.getSettings());
    if (scope === 'chat') {
      const list: Array<AiAgentProfile> = effectiveChatProfiles(next);
      for (let i: number = 0; i < list.length; i++) {
        if (list[i].id === cleanId) {
          next.activeAiProfileId = cleanId;
          next.assistantEndpointUrl = list[i].endpointUrl;
          next.assistantModel = list[i].model;
          break;
        }
      }
      this.host.patchCopilotState({ chatProbeResult: createIdleCopilotProbeResult() });
    } else {
      const list: Array<AiSpeechProfile> = effectiveSpeechProfiles(next);
      for (let i: number = 0; i < list.length; i++) {
        if (list[i].id === cleanId) {
          next.activeAiSpeechProfileId = cleanId;
          next.whisperFallbackUrl = list[i].endpointUrl;
          break;
        }
      }
      this.host.patchCopilotState({ speechProbeResult: createIdleCopilotProbeResult() });
    }
    await this.host.updateSettings(next);
  }

  public async createProfile(scope: AiSettingsProfileScope): Promise<void> {
    const next: UserSettings = copyUserSettings(this.host.getSettings());
    const useZh: boolean = AppStrings.currentLanguageCode() === 'zh';
    const newId: string = `${scope}_${Date.now()}`;
    if (scope === 'chat') {
      const list: Array<AiAgentProfile> = effectiveChatProfiles(next);
      if (list.length >= 12) {
        return;
      }
      const created: AiAgentProfile = createDefaultAiAgentProfile(newId);
      created.name = this.host.buildDefaultProfileName(useZh, scope, list.length + 1);
      list.push(created);
      next.aiProfiles = list;
      next.activeAiProfileId = newId;
      next.assistantEndpointUrl = created.endpointUrl;
      next.assistantModel = created.model;
      this.host.patchCopilotState({ chatProbeResult: createIdleCopilotProbeResult() });
    } else {
      const list: Array<AiSpeechProfile> = effectiveSpeechProfiles(next);
      if (list.length >= 12) {
        return;
      }
      const created: AiSpeechProfile = createDefaultAiSpeechProfile(newId);
      created.name = this.host.buildDefaultProfileName(useZh, scope, list.length + 1);
      list.push(created);
      next.aiSpeechProfiles = list;
      next.activeAiSpeechProfileId = newId;
      next.whisperFallbackUrl = created.endpointUrl;
      this.host.patchCopilotState({ speechProbeResult: createIdleCopilotProbeResult() });
    }
    await this.host.updateSettings(next);
  }

  public async duplicateProfile(scope: AiSettingsProfileScope, id: string): Promise<void> {
    const next: UserSettings = copyUserSettings(this.host.getSettings());
    const newId: string = `${scope}_${Date.now()}`;
    if (scope === 'chat') {
      const list: Array<AiAgentProfile> = effectiveChatProfiles(next);
      if (list.length >= 12) {
        return;
      }
      let src: AiAgentProfile = activeChatProfile(next);
      for (let i: number = 0; i < list.length; i++) {
        if (list[i].id === id) {
          src = list[i];
          break;
        }
      }
      const copy: AiAgentProfile = cloneAiAgentProfile(src);
      copy.id = newId;
      const baseName: string = copy.name.trim().length > 0 ? copy.name.trim() : 'AI Profile';
      copy.name = `${baseName}${AppStrings.get('ai_profile_copy_suffix')}`;
      list.push(copy);
      next.aiProfiles = list;
      next.activeAiProfileId = newId;
      next.assistantEndpointUrl = copy.endpointUrl;
      next.assistantModel = copy.model;
      try {
        await this.aiSecretStore.cloneSecret(
          this.scopedChatStorageKey(src.id),
          this.scopedChatStorageKey(newId),
          copy.secretPolicy
        );
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'duplicateProfile.cloneChatSecret', err as Object);
      }
      this.host.patchCopilotState({ chatProbeResult: createIdleCopilotProbeResult() });
    } else {
      const list: Array<AiSpeechProfile> = effectiveSpeechProfiles(next);
      if (list.length >= 12) {
        return;
      }
      let src: AiSpeechProfile = activeSpeechProfile(next);
      for (let i: number = 0; i < list.length; i++) {
        if (list[i].id === id) {
          src = list[i];
          break;
        }
      }
      const copy: AiSpeechProfile = cloneAiSpeechProfile(src);
      copy.id = newId;
      const baseName: string = copy.name.trim().length > 0 ? copy.name.trim() : 'Speech Profile';
      copy.name = `${baseName}${AppStrings.get('ai_profile_copy_suffix')}`;
      list.push(copy);
      next.aiSpeechProfiles = list;
      next.activeAiSpeechProfileId = newId;
      next.whisperFallbackUrl = copy.endpointUrl;
      try {
        await this.aiSecretStore.cloneSecret(
          this.scopedSpeechStorageKey(src.id),
          this.scopedSpeechStorageKey(newId),
          copy.secretPolicy
        );
      } catch (err2) {
        CohavoraLogger.warn(LOG_TAG, 'duplicateProfile.cloneSpeechSecret', err2 as Object);
      }
      this.host.patchCopilotState({ speechProbeResult: createIdleCopilotProbeResult() });
    }
    await this.host.updateSettings(next);
  }

  public async deleteProfile(scope: AiSettingsProfileScope, id: string): Promise<void> {
    const cleanId: string = id.trim();
    let next: UserSettings = copyUserSettings(this.host.getSettings());
    if (scope === 'chat') {
      if (effectiveChatProfiles(next).length <= 1) {
        return;
      }
      next = removeChatProfileAndCleanRefs(next, cleanId);
      try {
        await this.aiSecretStore.deleteSecret(this.scopedChatStorageKey(cleanId));
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'deleteProfile.deleteChatSecret', err as Object);
      }
      this.host.patchCopilotState({ chatProbeResult: createIdleCopilotProbeResult() });
    } else {
      const list: Array<AiSpeechProfile> = effectiveSpeechProfiles(next).filter((p: AiSpeechProfile) => p.id !== cleanId);
      if (list.length === 0) {
        return;
      }
      next.aiSpeechProfiles = list;
      if (next.activeAiSpeechProfileId === cleanId) {
        next.activeAiSpeechProfileId = list[0].id;
        next.whisperFallbackUrl = list[0].endpointUrl;
      }
      try {
        await this.aiSecretStore.deleteSecret(this.scopedSpeechStorageKey(cleanId));
      } catch (err2) {
        CohavoraLogger.warn(LOG_TAG, 'deleteProfile.deleteSpeechSecret', err2 as Object);
      }
      this.host.patchCopilotState({ speechProbeResult: createIdleCopilotProbeResult() });
    }
    await this.host.updateSettings(next);
  }

  public async probeChatProfile(profile: AiAgentProfile, draftKey?: string): Promise<void> {
    if (this.activeChatProbeReq !== null) {
      try {
        this.activeChatProbeReq.destroy();
      } catch (e) {
        CohavoraLogger.debug(LOG_TAG, 'probeChat.destroyPrev', CohavoraLogger.formatSafeError(e as Object));
      }
      this.activeChatProbeReq = null;
    }
    this.chatProbeEpoch += 1;
    const myEpoch: number = this.chatProbeEpoch;
    const key: string = draftKey !== undefined && draftKey.trim().length > 0
      ? draftKey.trim()
      : this.resolveChatSecretForProfile(this.host.getSettings(), profile);

    this.host.patchCopilotState({
      chatProbeResult: {
        ok: false,
        probing: true,
        statusCode: 0,
        latencyMs: 0,
        message: '',
        detectedDialect: profile.protocol
      }
    });

    const result: CopilotProbeResultUi = await AiStreamingTransport.probeConnection(
      profile,
      key,
      (req: http.HttpRequest | null) => {
        if (myEpoch === this.chatProbeEpoch) {
          this.activeChatProbeReq = req;
        } else if (req !== null) {
          try {
            req.destroy();
          } catch (dErr) {
            CohavoraLogger.debug(LOG_TAG, 'probeChat.destroyStale', CohavoraLogger.formatSafeError(dErr as Object));
          }
        }
      }
    );
    if (myEpoch === this.chatProbeEpoch) {
      this.activeChatProbeReq = null;
      this.host.patchCopilotState({ chatProbeResult: result });
    }
  }

  public async probeSpeechProfile(endpointUrl: string, model: string, draftKey?: string): Promise<void> {
    if (this.activeSpeechProbeReq !== null) {
      try {
        this.activeSpeechProbeReq.destroy();
      } catch (e) {
        CohavoraLogger.debug(LOG_TAG, 'probeSpeech.destroyPrev', CohavoraLogger.formatSafeError(e as Object));
      }
      this.activeSpeechProbeReq = null;
    }
    this.speechProbeEpoch += 1;
    const myEpoch: number = this.speechProbeEpoch;
    const s: UserSettings = this.host.getSettings();
    const isFollow: boolean = s.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT;
    const activeChat: AiAgentProfile = activeChatProfile(s);
    const activeSpeech: AiSpeechProfile = activeSpeechProfile(s);
    const key: string = draftKey !== undefined && draftKey.trim().length > 0
      ? draftKey.trim()
      : (isFollow
          ? this.resolveChatSecretForProfile(s, activeChat)
          : this.resolveSpeechSecretForProfile(s, activeSpeech));
    const headers: Record<string, string> = isFollow ? activeChat.customHeaders : activeSpeech.customHeaders;
    const connectMs: number = isFollow ? activeChat.connectTimeoutMs : activeSpeech.connectTimeoutMs;
    const idleMs: number = isFollow ? activeChat.idleTimeoutMs : activeSpeech.idleTimeoutMs;

    this.host.patchCopilotState({
      speechProbeResult: {
        ok: false,
        probing: true,
        statusCode: 0,
        latencyMs: 0,
        message: '',
        detectedDialect: undefined
      }
    });

    const result: CopilotProbeResultUi = await AiStreamingTransport.probeTranscriptionEndpoint(
      endpointUrl,
      model,
      key,
      headers,
      connectMs,
      idleMs,
      (req: http.HttpRequest | null) => {
        if (myEpoch === this.speechProbeEpoch) {
          this.activeSpeechProbeReq = req;
        } else if (req !== null) {
          try {
            req.destroy();
          } catch (dErr) {
            CohavoraLogger.debug(LOG_TAG, 'probeSpeech.destroyStale', CohavoraLogger.formatSafeError(dErr as Object));
          }
        }
      },
      activeSpeech.language.trim().length > 0 ? activeSpeech.language.trim() : s.aiVoiceInputLanguage,
      !isFollow,
      s.allowHttpCleartext
    );
    if (myEpoch === this.speechProbeEpoch) {
      this.activeSpeechProbeReq = null;
      this.host.patchCopilotState({ speechProbeResult: result });
    }
  }

  public clearCurrentAccountAiHistory(): boolean {
    if (this.historySaveTimerId >= 0) {
      clearTimeout(this.historySaveTimerId);
      this.historySaveTimerId = -1;
    }
    if (!this.aiHistoryStore.clear(this.resolveAiHistoryScopeKey())) return false;
    this.clearPendingCopilotImages();
    this.assistantSession.restorePersistedState({
      activeSessionId: '',
      sessions: []
    });
    return true;
  }

  public navigateToAiSettingsFromCopilot(
    caller: 'lobby' | 'meeting',
    subTab: AiSettingsSubTab = 'config',
    highlightItemId?: string
  ): void {
    this.callerBeforeAiSettings = caller;
    this.host.patchCopilotState({
      activeTab: 'settings',
      resetRouteToNone: true,
      settingsNavRequest: new SettingsNavRequest(
        SettingsPage.AiAssistant,
        Date.now(),
        0,
        subTab,
        highlightItemId,
        true
      )
    });
  }

  public returnFromAiSettingsToCaller(): void {
    const caller: 'lobby' | 'meeting' | null = this.callerBeforeAiSettings;
    this.callerBeforeAiSettings = null;
    if (caller === 'meeting' && this.host.isInMeeting()) {
      this.host.patchCopilotState({
        activeTab: 'meeting',
        resetRouteToNone: true,
        settingsNavRequest: null,
        settingsInSubPage: false,
        incrementSettingsResetNonce: true,
        incrementReopenMeetingNonce: true
      });
      return;
    }
    this.host.patchCopilotState({
      activeTab: 'home',
      resetRouteToNone: true,
      settingsNavRequest: null,
      settingsInSubPage: false,
      incrementSettingsResetNonce: true,
      incrementReopenLobbyNonce: true
    });
  }

  public async pickCopilotImages(): Promise<void> {
    const cur: Array<CopilotImageAttachment> = this.host.getCopilotPendingImages();
    const remaining: number = 4 - cur.length;
    if (remaining <= 0) {
      this.host.patchCopilotState({ statusBannerText: AppStrings.get('copilot_image_limit_toast') });
      return;
    }
    const revision: number = this.imageDraftRevision;
    const scope: string = this.resolveAiHistoryScopeKey();
    try {
      const res = await AiImageAttachmentProcessor.pickAndProcessImages(remaining);
      if (revision !== this.imageDraftRevision || scope !== this.resolveAiHistoryScopeKey()) return;
      if (res.images.length > 0) {
        const merged: Array<CopilotImageAttachment> = this.host.getCopilotPendingImages().concat(res.images).slice(0, 4);
        this.host.patchCopilotState({ copilotPendingImages: merged });
      }
      if (res.skippedOversizeCount > 0) {
        this.host.patchCopilotState({ statusBannerText: AppStrings.get('copilot_image_too_large_toast') });
      } else if (res.failedCount > 0 && res.images.length === 0) {
        this.host.patchCopilotState({ statusBannerText: AppStrings.get('copilot_image_process_failed') });
      }
    } catch (pickErr) {
      if (revision !== this.imageDraftRevision || scope !== this.resolveAiHistoryScopeKey()) return;
      CohavoraLogger.warn(LOG_TAG, 'pickCopilotImages', pickErr as Object);
      this.host.patchCopilotState({ statusBannerText: AppStrings.get('copilot_image_process_failed') });
    }
  }

  public removePendingCopilotImage(imageId: string): void {
    const next: Array<CopilotImageAttachment> = [];
    const cur: Array<CopilotImageAttachment> = this.host.getCopilotPendingImages();
    for (let i: number = 0; i < cur.length; i++) {
      if (cur[i].id !== imageId) {
        next.push(cur[i]);
      }
    }
    this.host.patchCopilotState({ copilotPendingImages: next });
  }

  public clearPendingCopilotImages(): void {
    this.imageDraftRevision++;
    if (this.host.getCopilotPendingImages().length > 0) {
      this.host.patchCopilotState({ copilotPendingImages: [] });
    }
  }

  public toggleCopilotVoiceInput(target: VoiceInputTarget): void {
    const cur: VoiceInputUiState = this.voiceInputController.getState();
    if (cur.target === target && cur.phase !== VoiceInputPhase.IDLE) {
      this.voiceInputController.stop().catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'voiceInput.stop', err);
      });
      return;
    }
    const s: UserSettings = this.host.getSettings();
    const activeChat: AiAgentProfile = activeChatProfile(s);
    const resolvedSpeech: AiSpeechProfile = resolveSpeechProfileForRuntime(s);
    const isCustomSpeech: boolean = s.aiSpeechSourceMode === AiSpeechSourceMode.CUSTOM_PROFILE;
    const chatSecret: string = this.resolveChatSecretForProfile(s, activeChat);
    const speechSecret: string = isCustomSpeech
      ? this.resolveSpeechSecretForProfile(s, resolvedSpeech)
      : chatSecret;
    const uiLangTag: string = AppLocale.bcp47TagForCode(AppStrings.currentLanguageCode());
    const mState: MeetingUiState = this.host.getMeetingState();
    const inMeeting: boolean = this.host.isInMeeting();
    this.voiceInputController.start({
      target: target,
      mode: s.aiVoiceInputMode,
      endpoint: activeChat.endpointUrl,
      customSpeechEndpoint: isCustomSpeech ? resolvedSpeech.endpointUrl : '',
      apiKey: chatSecret,
      customSpeechModel: resolvedSpeech.model,
      customSpeechApiKey: isCustomSpeech ? speechSecret : '',
      inMeeting: inMeeting,
      meetingMicActive: inMeeting && mState.micEnabled,
      e2eeEnabled: inMeeting && mState.e2eeEnabled,
      languageTag: uiLangTag,
      vadAutoSegment: s.aiVadAutoSegment,
      vadThresholdDb: s.aiVadThresholdDb,
      vadSilenceCommitMs: s.aiVadSilenceCommitMs,
      language: resolvedSpeech.language.trim().length > 0 ? resolvedSpeech.language : s.aiVoiceInputLanguage,
      prompt: resolvedSpeech.prompt.trim().length > 0 ? resolvedSpeech.prompt : s.aiVoiceInputPrompt,
      customHeaders: resolvedSpeech.customHeaders,
      connectTimeoutMs: resolvedSpeech.connectTimeoutMs,
      idleTimeoutMs: resolvedSpeech.idleTimeoutMs,
      allowCleartextHttp: s.allowHttpCleartext
    }).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'voiceInput.start', err);
    });
  }

  public cancelCopilotVoiceInput(): void {
    this.voiceInputController.cancel().catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'cancelCopilotVoiceInput', err);
    });
  }

  public clearCopilotVoiceInputError(): void {
    this.voiceInputController.clearError();
  }

  public askCopilot(prompt: string): void {
    this.sendCopilotPrompt(prompt, this.assistantSession.getActiveChips());
  }

  public sendCopilotFollowup(followup: CopilotFollowupUi): void {
    // Dedicated follow-up path: validates generation/permissions and NEVER consumes
    // copilotPendingImages, active composer chips, or user draft text.
    const executor = this.host.getAssistantExecutor();
    if (!this.assistantSession.validateAndRecordFollowupClick(followup, executor)) {
      return;
    }
    const s: UserSettings = this.host.getSettings();
    const profile: AiAgentProfile = activeChatProfile(s);
    const apiKey: string = this.resolveChatSecretForProfile(s, profile);
    this.assistantSession.askWithProfile(
      followup.prompt,
      executor,
      profile,
      apiKey,
      [],
      undefined,
      []
    ).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'sendCopilotFollowup', err);
    });
  }

  public sendCopilotPrompt(prompt: string, contextChips?: Array<CopilotContextChipKind>): void {
    const s: UserSettings = this.host.getSettings();
    const profile: AiAgentProfile = activeChatProfile(s);
    const apiKey: string = this.resolveChatSecretForProfile(s, profile);
    const images: Array<CopilotImageAttachment> = this.host.getCopilotPendingImages().slice();
    if (prompt.trim().length === 0 && images.length === 0 && (contextChips === undefined || contextChips.length === 0)) {
      return;
    }
    this.clearPendingCopilotImages();
    this.assistantSession.askWithProfile(
      prompt,
      this.host.getAssistantExecutor(),
      profile,
      apiKey,
      contextChips,
      undefined,
      images
    ).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'sendCopilotPrompt', err);
    });
  }

  public getCopilotSlashCommands(prefix: string = '', inMeeting: boolean = this.host.isInMeeting()): Array<CopilotSlashCommand> {
    if (prefix.length === 0) {
      const lang: string = AppStrings.currentLanguageCode();
      if (lang !== this.cachedSlashLang) {
        this.cachedSlashLobby = this.assistantSession.getSlashCommands('', false);
        this.cachedSlashMeeting = this.assistantSession.getSlashCommands('', true);
        this.cachedSlashLang = lang;
      }
      return inMeeting ? this.cachedSlashMeeting : this.cachedSlashLobby;
    }
    return this.assistantSession.getSlashCommands(prefix, inMeeting);
  }

  public getCopilotQuickPromptHints(inMeeting: boolean = this.host.isInMeeting()): Array<string> {
    const lang: string = AppStrings.currentLanguageCode();
    if (lang !== this.cachedHintsLang) {
      const useZh: boolean = lang === 'zh';
      this.cachedHintsLobby = this.host.buildQuickPromptHints(useZh, false);
      this.cachedHintsMeeting = this.host.buildQuickPromptHints(useZh, true);
      this.cachedHintsLang = lang;
    }
    return inMeeting ? this.cachedHintsMeeting : this.cachedHintsLobby;
  }

  public changeCopilotChatMode(mode: AiChatMode): void {
    this.assistantSession.setChatMode(mode);
    if (this.host.getSettings().aiChatMode !== mode) {
      const next: UserSettings = copyUserSettings(this.host.getSettings());
      next.aiChatMode = mode;
      this.host.updateSettings(next).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'changeCopilotChatMode', err);
      });
    }
  }

  public toggleCopilotE2eeAuth(authorized: boolean): void {
    this.assistantSession.setE2eeAuthorized(authorized);
  }

  public createCopilotSession(): void {
    this.assistantSession.createSession();
  }

  public switchCopilotSession(sessionId: string): void {
    this.assistantSession.switchSession(sessionId);
  }

  public renameCopilotSession(sessionId: string, newTitle: string): void {
    this.assistantSession.renameSession(sessionId, newTitle);
  }

  public deleteCopilotSession(sessionId: string): void {
    this.assistantSession.deleteSession(sessionId);
  }

  public exportCopilotMarkdown(): void {
    const md: string = this.assistantSession.exportCurrentSessionMarkdown();
    if (md.trim().length === 0) {
      return;
    }
    OhosFileExporter.saveTextWithPicker(
      this.context,
      `cohavora-copilot-${Date.now()}.md`,
      md
    ).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'exportCopilotMarkdown', err);
    });
  }

  public retryCopilotLastTurn(): void {
    const s: UserSettings = this.host.getSettings();
    const profile: AiAgentProfile = activeChatProfile(s);
    const apiKey: string = this.resolveChatSecretForProfile(s, profile);
    this.assistantSession.retryLastTurn(this.host.getAssistantExecutor(), profile, apiKey).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'retryCopilotLastTurn', err);
    });
  }

  public regenerateCopilotMessage(messageId: string): void {
    const s: UserSettings = this.host.getSettings();
    const profile: AiAgentProfile = activeChatProfile(s);
    const apiKey: string = this.resolveChatSecretForProfile(s, profile);
    this.assistantSession.regenerateMessage(messageId, this.host.getAssistantExecutor(), profile, apiKey).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'regenerateCopilotMessage', err);
    });
  }

  public editAndResendCopilotMessage(
    messageId: string,
    newText: string,
    chips: Array<CopilotContextChipKind>
  ): void {
    const s: UserSettings = this.host.getSettings();
    const profile: AiAgentProfile = activeChatProfile(s);
    const apiKey: string = this.resolveChatSecretForProfile(s, profile);
    this.assistantSession.editAndResendMessage(
      messageId,
      newText,
      this.host.getAssistantExecutor(),
      chips,
      profile,
      apiKey
    ).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'editAndResendCopilotMessage', err);
    });
  }

  public toggleCopilotChip(chip: CopilotContextChipKind): void {
    const cur: Array<CopilotContextChipKind> = this.assistantSession.getActiveChips().slice();
    const idx: number = cur.indexOf(chip);
    if (idx >= 0) {
      cur.splice(idx, 1);
    } else {
      cur.push(chip);
    }
    this.assistantSession.setActiveChips(cur);
  }

  public handleCopilotSlashCommand(command: CopilotSlashCommand): void {
    const lower: string = command.command.trim().toLowerCase();
    if (command.immediate && lower !== '/ask' && lower !== '/agent' && lower !== '/clear') {
      this.sendCopilotPrompt(command.template, command.autoChips);
    }
  }

  public changeCaptionDisplayMode(mode: AiCaptionDisplayMode): void {
    if (this.host.getSettings().captionDisplayMode === mode) {
      return;
    }
    const next: UserSettings = copyUserSettings(this.host.getSettings());
    next.captionDisplayMode = mode;
    this.host.updateSettings(next).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'changeCaptionDisplayMode', err);
    });
  }

  public cancelCopilot(): void {
    this.assistantSession.cancel();
  }

  public confirmCopilotAction(actionId: string): void {
    this.assistantSession.confirmPendingAction(actionId, this.host.getAssistantExecutor()).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'confirmCopilotAction', err);
    });
  }

  public rejectCopilotAction(actionId: string): void {
    this.assistantSession.rejectPendingAction(actionId);
  }

  public clearCopilot(): void {
    this.clearPendingCopilotImages();
    this.assistantSession.clear();
  }

  public saveGeneratedMinutes(minutes: StructuredMeetingMinutes): void {
    const mState: MeetingUiState = this.host.getMeetingState();
    const meetingId: string = mState.meetingId;
    const e2eeRequired: boolean = mState.e2eeEnabled;
    const allowEncrypted: boolean = this.host.getSettings().persistEncryptedMeetingHistory;
    const item: SavedMeetingMinutesItem = AiMeetingMinutes.buildSavedItem(meetingId, minutes, e2eeRequired);
    const updated: Array<SavedMeetingMinutesItem> = this.minutesHistoryStore.saveItem(
      this.context.filesDir,
      item,
      this.currentMinutesScopeKey(),
      allowEncrypted
    );
    this.host.patchCopilotState({ savedMinutesList: updated });
  }

  public deleteSavedMinutes(id: string): void {
    const allowEncrypted: boolean = this.host.getSettings().persistEncryptedMeetingHistory;
    const updated: Array<SavedMeetingMinutesItem> = this.minutesHistoryStore.deleteById(
      this.context.filesDir,
      id,
      this.currentMinutesScopeKey(),
      allowEncrypted
    );
    this.host.patchCopilotState({ savedMinutesList: updated });
  }

  public exportSavedMinutesMarkdown(item: SavedMeetingMinutesItem): void {
    const cleanTitle: string = item.meetingTitle.length > 0 ? item.meetingTitle : 'minutes';
    const safeName: string = cleanTitle.replace(/[^A-Za-z0-9_\-\u4e00-\u9fa5]/g, '_');
    OhosFileExporter.saveTextWithPicker(
      this.context,
      `${safeName}.md`,
      item.markdown
    ).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'exportSavedMinutesMarkdown', err);
    });
  }

  private clearAutoMinutesDebounce(): void {
    this.autoMinutesTimerRevision++;
    if (this.autoMinutesDebounceTimerId >= 0) {
      clearTimeout(this.autoMinutesDebounceTimerId);
      this.autoMinutesDebounceTimerId = -1;
    }
  }

  private cancelMinutesGenerator(request: AutoMinutesRequest): void {
    try {
      request.handle.cancel();
    } catch (cErr) {
      CohavoraLogger.debug(LOG_TAG, 'cancelAiMeetingMinutes', CohavoraLogger.formatSafeError(cErr as Object));
    }
  }

  private releaseForegroundMinutes(keepFinal: boolean): void {
    const current: AutoMinutesRequest | null = this.autoMinutesRequest;
    if (current === null) return;
    // A final snapshot belongs to its original meeting even after the next meeting starts.
    // A cancelled generator, on the other hand, must not publish even a local fallback.
    this.autoMinutesRequest = null;
    if (keepFinal && current.finalSnapshot && current.scope === this.currentMinutesScopeKey()) {
      this.backgroundFinalMinutes.add(current);
    } else {
      this.cancelMinutesGenerator(current);
    }
  }

  private clearMinutesBusy(): void {
    if (this.autoMinutesRequest === null && this.host.getMinutesGenerating()) {
      this.host.patchCopilotState({ minutesGenerating: false });
    }
  }

  public cancelAiMeetingMinutes(): void {
    this.clearAutoMinutesDebounce();
    this.releaseForegroundMinutes(false);
    this.backgroundFinalMinutes.forEach((request: AutoMinutesRequest): void => {
      this.cancelMinutesGenerator(request);
    });
    this.backgroundFinalMinutes.clear();
    this.clearMinutesBusy();
  }

  private resetAutoMinutesTracking(): void {
    this.lastAutoMinutesMeetingId = '';
    this.lastAutoMinutesChatCount = 0;
    this.lastAutoMinutesTranscriptSig = '';
    this.clearAutoMinutesDebounce();
    if (this.autoMinutesRequest !== null && !this.autoMinutesRequest.finalSnapshot) {
      this.releaseForegroundMinutes(false);
      this.clearMinutesBusy();
    }
  }

  private trackAutoMinutesMeeting(meetingId: string): void {
    if (meetingId === this.lastAutoMinutesMeetingId) return;
    this.lastAutoMinutesMeetingId = meetingId;
    this.lastAutoMinutesChatCount = 0;
    this.lastAutoMinutesTranscriptSig = '';
    if (this.autoMinutesRequest !== null && (this.autoMinutesRequest.finalSnapshot ||
      this.autoMinutesRequest.meetingId !== meetingId)) {
      this.releaseForegroundMinutes(true);
      this.clearMinutesBusy();
    }
  }

  private handleTranscriptSegmentsForAutoMinutes(segments: Array<TranscriptSegment>): void {
    if (!this.host.isInMeeting() || !this.host.getSettings().copilotAutoMinutes) {
      return;
    }
    const mState: MeetingUiState = this.meetingEngine.getState();
    if (!mState.connected || mState.meetingId.length === 0) {
      return;
    }
    this.trackAutoMinutesMeeting(mState.meetingId);
    if (segments.length === 0) {
      return;
    }
    const lastSeg: TranscriptSegment = segments[segments.length - 1];
    const sig: string = `${segments.length}:${lastSeg.segmentId}:${lastSeg.isFinal ? '1' : '0'}:${lastSeg.text.length}`;
    if (sig !== this.lastAutoMinutesTranscriptSig) {
      this.lastAutoMinutesTranscriptSig = sig;
      this.scheduleAutoMeetingMinutesRefresh();
    }
  }

  public handleChatActivityForAutoMinutes(mState: MeetingUiState, nextInMeeting: boolean): void {
    if (nextInMeeting && mState.connected) {
      this.trackAutoMinutesMeeting(mState.meetingId);
      if (!this.host.getSettings().copilotAutoMinutes) return;
      const chatCount: number = mState.chatMessages.length;
      if (chatCount > 0 && chatCount > this.lastAutoMinutesChatCount) {
        this.lastAutoMinutesChatCount = chatCount;
        this.scheduleAutoMeetingMinutesRefresh();
      }
    } else if (!nextInMeeting) {
      this.resetAutoMinutesTracking();
    }
  }

  private scheduleAutoMeetingMinutesRefresh(): void {
    this.clearAutoMinutesDebounce();
    const revision: number = this.autoMinutesTimerRevision;
    const scope: string = this.currentMinutesScopeKey();
    const meetingId: string = this.lastAutoMinutesMeetingId;
    this.autoMinutesDebounceTimerId = setTimeout(() => {
      if (revision !== this.autoMinutesTimerRevision) return;
      this.autoMinutesDebounceTimerId = -1;
      this.refreshAutoMinutesIfCurrent(scope, meetingId);
    }, AUTO_MINUTES_DEBOUNCE_MS);
  }

  private refreshAutoMinutesIfCurrent(scope: string, meetingId: string): void {
    if (!this.host.isInMeeting() || scope !== this.currentMinutesScopeKey()) return;
    const state: MeetingUiState = this.meetingEngine.getState();
    if (state.connected && state.meetingId === meetingId) {
      this.runAutoMeetingMinutes(state, false);
    }
  }

  private ownsAutoMinutes(request: AutoMinutesRequest): boolean {
    return request === this.autoMinutesRequest || this.backgroundFinalMinutes.has(request);
  }

  private canSaveAutoMinutes(request: AutoMinutesRequest): boolean {
    if (!this.ownsAutoMinutes(request) || request.scope !== this.currentMinutesScopeKey()) return false;
    if (request.finalSnapshot) return true;
    return request.pendingMeetingId.length === 0 && this.host.isInMeeting() &&
      this.meetingEngine.getState().meetingId === request.meetingId;
  }

  public autoSaveMeetingMinutesIfEnabled(snap: MeetingUiState): void {
    this.clearAutoMinutesDebounce();
    this.runAutoMeetingMinutes(snap, true);
  }

  private runAutoMeetingMinutes(snap: MeetingUiState, showSavedBanner: boolean): void {
    const s: UserSettings = this.host.getSettings();
    if (!s.copilotAutoMinutes || snap.meetingId.length === 0 ||
      (snap.transcripts.length === 0 && snap.chatMessages.length === 0)) {
      return;
    }
    const scope: string = this.currentMinutesScopeKey();
    const current: AutoMinutesRequest | null = this.autoMinutesRequest;
    if (current !== null) {
      if (!showSavedBanner && !current.finalSnapshot && current.scope === scope &&
        current.meetingId === snap.meetingId) {
        // Coalesce refreshes, then read the latest state once the current request settles.
        current.pendingMeetingId = snap.meetingId;
        return;
      }
      this.releaseForegroundMinutes(true);
    }
    const segCopy = snap.transcripts.slice();
    const chatCopy = snap.chatMessages.slice();
    const title: string = snap.title.length > 0 ? snap.title : 'Cohavora';
    const meetingId: string = snap.meetingId;
    const activeProf: AiAgentProfile = activeChatProfile(s);
    const ep: string = activeProf.endpointUrl.trim().length > 0
      ? activeProf.endpointUrl.trim()
      : s.assistantEndpointUrl.trim();
    const key: string = this.resolveChatSecretForProfile(s, activeProf);
    const model: string = activeProf.model.trim().length > 0
      ? activeProf.model.trim()
      : s.assistantModel.trim();
    const encrypted: boolean = snap.e2eeEnabled;
    const request: AutoMinutesRequest = {
      handle: { cancel: () => {} },
      scope: scope,
      meetingId: meetingId,
      finalSnapshot: showSavedBanner,
      pendingMeetingId: ''
    };
    this.autoMinutesRequest = request;
    this.host.patchCopilotState({
      minutesGenerating: true,
      minutesErrorText: ''
    });

    if (!this.ownsAutoMinutes(request)) return;
    AiMeetingMinutes.generate(
      title,
      segCopy,
      ep,
      key,
      model,
      (): boolean => !encrypted,
      chatCopy,
      {
        protocol: activeProf.protocol,
        customHeaders: activeProf.customHeaders,
        connectTimeoutMs: activeProf.connectTimeoutMs,
        idleTimeoutMs: activeProf.idleTimeoutMs,
        reasoningEffort: activeProf.reasoningEffort,
        temperature: activeProf.temperature,
        meetingNumber: snap.meetingNumber,
        cancelHandle: request.handle
      }
    ).then((minutes: StructuredMeetingMinutes) => {
      if (!this.canSaveAutoMinutes(request)) return;
      const allowEncrypted: boolean = this.host.getSettings().persistEncryptedMeetingHistory;
      const savedItem: SavedMeetingMinutesItem = AiMeetingMinutes.buildSavedItem(
        meetingId,
        minutes,
        encrypted
      );
      const updated: Array<SavedMeetingMinutesItem> = this.minutesHistoryStore.saveItem(
        this.context.filesDir,
        savedItem,
        scope,
        allowEncrypted
      );
      if (request !== this.autoMinutesRequest) {
        this.host.patchCopilotState({ savedMinutesList: updated });
        return;
      }
      const sourceLabel: string =
        minutes.minutesSource === MeetingMinutesSource.AI_GENERATED || minutes.source === 'llm_enhanced'
          ? AppStrings.get('minutes_source_ai')
          : (minutes.minutesSource === MeetingMinutesSource.MANUAL
              ? AppStrings.get('minutes_source_manual')
              : AppStrings.get('minutes_source_local_auto'));
      const errMsg: string = minutes.errorMessage.trim().length > 0
        ? AppStrings.format('minutes_cloud_failed_notice', minutes.errorMessage.trim())
        : '';
      this.host.patchCopilotState({
        savedMinutesList: updated,
        minutesErrorText: errMsg,
        minutesSourceLabel: sourceLabel,
        statusBannerText: showSavedBanner ? AppStrings.get('minutes_auto_saved') : undefined
      });
    }).catch((err: Error) => {
      if (!this.canSaveAutoMinutes(request)) return;
      CohavoraLogger.warn(LOG_TAG, 'runAutoMeetingMinutes', err as Object);
      if (request !== this.autoMinutesRequest) return;
      const msg: string = err instanceof Error ? err.message : String(err);
      this.host.patchCopilotState({
        minutesErrorText: msg.trim().length > 0
          ? AppStrings.format('minutes_cloud_failed_notice', msg.trim())
          : ''
      });
    }).finally(() => {
      this.backgroundFinalMinutes.delete(request);
      if (request !== this.autoMinutesRequest) return;
      this.autoMinutesRequest = null;
      if (request.pendingMeetingId.length > 0) {
        this.refreshAutoMinutesIfCurrent(scope, request.pendingMeetingId);
      }
      this.clearMinutesBusy();
    });
  }

  public getMediaDeviceSummary(): AssistantMediaDeviceSummary {
    const routeCtrl = this.meetingEngine.getAudioRouteController();
    const available: Array<string> = [];
    const speakers: Array<AssistantMediaDeviceEntry> = [];
    const routeObjs = routeCtrl.listAvailableRoutes();
    const activeRouteStr: string = String(routeCtrl.getActiveRoute());
    for (let i: number = 0; i < routeObjs.length; i++) {
      const rk: string = String(routeObjs[i].kind);
      available.push(rk);
      speakers.push({
        id: rk,
        name: routeObjs[i].label,
        isDefault: rk === activeRouteStr,
        kind: rk
      });
    }
    const settings: UserSettings = this.host.getSettings();
    const mState: MeetingUiState = this.host.getMeetingState();
    const camFacing: string = settings.preferFrontCamera ? 'front' : 'back';
    return {
      cameraFacing: camFacing,
      audioRoute: activeRouteStr,
      availableRoutes: available,
      micEnabled: mState.micEnabled,
      cameraEnabled: mState.cameraEnabled,
      cameras: [
        { id: 'front', name: 'Front Camera', isDefault: camFacing === 'front', kind: 'camera' },
        { id: 'back', name: 'Back Camera', isDefault: camFacing === 'back', kind: 'camera' }
      ],
      microphones: [
        { id: 'default_mic', name: 'System Microphone', isDefault: true, kind: 'microphone' }
      ],
      speakers: speakers,
      selectedCameraDeviceId: camFacing,
      selectedMicrophoneDeviceId: 'default_mic',
      selectedSpeakerDeviceId: activeRouteStr,
      preferFrontCamera: settings.preferFrontCamera,
      activeAudioRoute: activeRouteStr
    };
  }

  public async executeAssistantWriteTool(
    toolId: string,
    argsJson: string,
    onCreateImmediateMeeting: (
      micOn: boolean,
      camOn: boolean,
      e2eeRequired: boolean,
      key: string,
      customTitle: string,
      durationMin: number
    ) => Promise<boolean>,
    onJoinMeeting: (
      code: string,
      password: string,
      micOn: boolean,
      camOn: boolean,
      e2eeEnabled: boolean,
      e2eeKey: string
    ) => Promise<boolean>,
    onCancelScheduledMeeting: (meetingId: string) => Promise<void>
  ): Promise<string> {
    const args: Record<string, Object> = JsonFieldReader.parseRecord(argsJson) ?? {};

    if (toolId === 'set_microphone_muted') {
      const muted: boolean = JsonFieldReader.bool(args, 'muted', true);
      if (this.meetingEngine.getState().micEnabled === muted) {
        await this.meetingEngine.toggleMicrophone(true);
      }
      return JSON.stringify({ ok: true, micMuted: !this.meetingEngine.getState().micEnabled });
    }
    if (toolId === 'set_camera_enabled') {
      const enabled: boolean = JsonFieldReader.bool(args, 'enabled', false);
      if (this.meetingEngine.getState().cameraEnabled !== enabled) {
        await this.meetingEngine.toggleCamera(true);
      }
      return JSON.stringify({ ok: true, cameraEnabled: this.meetingEngine.getState().cameraEnabled });
    }
    if (toolId === 'send_meeting_chat') {
      const msg: string = JsonFieldReader.str(args, 'message').trim();
      this.meetingEngine.sendChatMessage(msg, null, '');
      return JSON.stringify({ ok: true, sent: true });
    }
    if (toolId === 'control_collaboration_state') {
      const act: string = JsonFieldReader.str(args, 'action').trim();
      if (act === 'stop_screen_share') {
        await this.meetingEngine.stopScreenShare();
      } else if (act === 'activate_whiteboard') {
        this.host.openWhiteboardRoute();
      } else if (act === 'set_screen_share_quality') {
        const res: string = JsonFieldReader.str(args, 'resolution', '1080p');
        const nextShare: ShareProtectionOptions = copyShareProtectionOptions(this.host.getShareOptions());
        nextShare.highClarity = res === '1440p' || JsonFieldReader.num(args, 'fps', 30) === 20;
        this.host.updateShareOptions(nextShare);
      }
      return JSON.stringify({ ok: true, action: act });
    }
    if (toolId === 'leave_meeting') {
      const endAll: boolean = JsonFieldReader.bool(args, 'end_for_all', false);
      await this.host.leaveOrEndMeeting(endAll);
      return JSON.stringify({ ok: true, endForAll: endAll });
    }
    if (toolId === 'moderate_participants') {
      const mState: MeetingUiState = this.meetingEngine.getState();
      if (!this.host.isInMeeting() || mState.meetingId.length === 0) {
        return JSON.stringify({ ok: false, error: 'In-meeting only operation.' });
      }
      if (mState.localRole !== ParticipantRole.HOST) {
        return JSON.stringify({ ok: false, error: AppStrings.get('share_host_permission_denied') });
      }
      const act: string = JsonFieldReader.str(args, 'action').trim();
      const targetId: string = JsonFieldReader.str(args, 'target_user_id').trim();
      if (act === 'whiteboard_access') {
        let wbOk: boolean = true;
        if (args['whiteboard_locked'] !== undefined) {
          wbOk = this.meetingEngine.setWhiteboardLocked(JsonFieldReader.bool(args, 'whiteboard_locked', false)) && wbOk;
        }
        if (args['whiteboard_writers_open'] !== undefined) {
          wbOk = this.meetingEngine.setWhiteboardWritersOpen(JsonFieldReader.bool(args, 'whiteboard_writers_open', true)) && wbOk;
        }
        return JSON.stringify({ ok: wbOk, action: act });
      }
      if (act === 'mute_all') {
        const remoteTargets: Array<string> = [];
        for (let i: number = 0; i < mState.participants.length; i++) {
          const p = mState.participants[i];
          if (!p.isLocal && p.identity.length > 0 && !p.identity.startsWith('lk-agent-')) {
            remoteTargets.push(p.identity);
          }
        }
        if (remoteTargets.length === 0) {
          return JSON.stringify({ ok: false, error: AppStrings.get('tool_err_participant_not_in_room') });
        }
        const muted: boolean = JsonFieldReader.bool(args, 'muted', true);
        const allowSelfUnmute: boolean = JsonFieldReader.bool(args, 'allow_self_unmute', true);
        this.meetingEngine.sendModerationCommand(
          muted ? ModerationCommandType.MUTE_ALL : ModerationCommandType.UNMUTE_ALL,
          '',
          muted
        );
        const streamOk: boolean = this.meetingEngine.sendParticipantMediaModeration(remoteTargets, null, !muted);
        return JSON.stringify({ ok: streamOk, action: act, muted: muted, allowSelfUnmute: allowSelfUnmute });
      }
      if (targetId.length === 0 || targetId === mState.localIdentity) {
        return JSON.stringify({ ok: false, error: AppStrings.get('tool_err_cannot_moderate_self') });
      }
      if (targetId.startsWith('lk-agent-')) {
        return JSON.stringify({ ok: false, error: AppStrings.get('tool_err_cannot_moderate_agent') });
      }
      let targetInRoom: boolean = false;
      for (let i: number = 0; i < mState.participants.length; i++) {
        if (!mState.participants[i].isLocal && mState.participants[i].identity === targetId) {
          targetInRoom = true;
          break;
        }
      }
      if (!targetInRoom) {
        return JSON.stringify({ ok: false, error: AppStrings.get('tool_err_participant_not_in_room') });
      }
      if (act === 'set_participant_mic') {
        const enabled: boolean = JsonFieldReader.bool(args, 'enabled', false);
        this.meetingEngine.sendModerationCommand(ModerationCommandType.MUTE_PARTICIPANT, targetId, enabled);
        const sent: boolean = this.meetingEngine.sendParticipantMediaModeration([targetId], null, enabled);
        return JSON.stringify({ ok: sent, action: act, targetUserId: targetId, enabled: enabled });
      }
      if (act === 'set_participant_camera') {
        const enabled: boolean = JsonFieldReader.bool(args, 'enabled', false);
        const sent: boolean = this.meetingEngine.sendParticipantMediaModeration([targetId], enabled, null);
        return JSON.stringify({ ok: sent, action: act, targetUserId: targetId, enabled: enabled });
      }
      if (act === 'transfer_host') {
        await this.host.transferMeetingHost(targetId);
        return JSON.stringify({ ok: true, action: act, targetUserId: targetId });
      }
      if (act === 'kick_participant') {
        const kickReason: string = JsonFieldReader.str(args, 'reason').trim();
        await this.host.removeMeetingParticipant(targetId);
        return JSON.stringify({ ok: true, action: act, targetUserId: targetId, reason: kickReason });
      }
      return JSON.stringify({ ok: false, error: `Unsupported moderation action: ${act}` });
    }
    if (toolId === 'update_client_preferences') {
      const next: UserSettings = copyUserSettings(this.host.getSettings());
      if (args['enable_microphone_on_join'] !== undefined) {
        next.defaultMicOn = JsonFieldReader.bool(args, 'enable_microphone_on_join', next.defaultMicOn);
      }
      if (args['enable_camera_on_join'] !== undefined) {
        next.defaultCameraOn = JsonFieldReader.bool(args, 'enable_camera_on_join', next.defaultCameraOn);
      }
      if (args['cam_mirror'] !== undefined) {
        next.mirrorLocalCamera = JsonFieldReader.bool(args, 'cam_mirror', next.mirrorLocalCamera);
      }
      if (args['mirror_mode'] !== undefined) {
        next.mirrorLocalCamera = JsonFieldReader.str(args, 'mirror_mode') !== 'off';
      }
      if (args['prefer_front_camera'] !== undefined) {
        next.preferFrontCamera = JsonFieldReader.bool(args, 'prefer_front_camera', next.preferFrontCamera);
      }
      if (args['keep_screen_on'] !== undefined) {
        next.keepScreenOnInMeeting = JsonFieldReader.bool(args, 'keep_screen_on', next.keepScreenOnInMeeting);
      }
      if (args['all_meetings_e2ee'] !== undefined) {
        next.e2eeEnabled = JsonFieldReader.bool(args, 'all_meetings_e2ee', next.e2eeEnabled);
      } else if (args['quick_meetings_e2ee'] !== undefined) {
        next.e2eeEnabled = JsonFieldReader.bool(args, 'quick_meetings_e2ee', next.e2eeEnabled);
      }
      if (args['copilot_auto_captions'] !== undefined) {
        next.copilotAutoCaptions = JsonFieldReader.bool(args, 'copilot_auto_captions', next.copilotAutoCaptions);
      }
      if (args['copilot_translate'] !== undefined) {
        next.copilotTranslateEnabled = JsonFieldReader.bool(args, 'copilot_translate', next.copilotTranslateEnabled);
      }
      if (args['copilot_auto_minutes'] !== undefined) {
        next.copilotAutoMinutes = JsonFieldReader.bool(args, 'copilot_auto_minutes', next.copilotAutoMinutes);
      }
      if (args['camera_video_codec'] !== undefined) {
        const rawCodec: string = JsonFieldReader.str(args, 'camera_video_codec').toLowerCase();
        const mappedCodec: VideoCodecPreference = normalizeVideoCodecPreference(rawCodec);
        next.videoCodecPreference = mappedCodec;
        if (
          (mappedCodec === VideoCodecPreference.VP8 ||
            mappedCodec === VideoCodecPreference.VP9 ||
            mappedCodec === VideoCodecPreference.AV1) &&
          next.videoEncoderMode === VideoEncoderMode.HARDWARE_FIRST
        ) {
          next.videoEncoderMode = VideoEncoderMode.AUTO;
        }
      }
      if (args['theme'] !== undefined) {
        const rawTheme: string = JsonFieldReader.str(args, 'theme').toLowerCase();
        if (rawTheme === 'system' || rawTheme === 'auto' || rawTheme === 'follow_system') {
          next.appearanceMode = AppearanceMode.SYSTEM;
        } else if (rawTheme === 'dark' || rawTheme === 'obsidian') {
          next.appearanceMode = AppearanceMode.OBSIDIAN;
        } else if (rawTheme === 'teal') {
          next.appearanceMode = AppearanceMode.TEAL;
        } else if (rawTheme === 'light' || rawTheme === 'business_light') {
          next.appearanceMode = AppearanceMode.BUSINESS_LIGHT;
        }
      }
      if (args['visual_effect_mode'] !== undefined) {
        const rawFx: string = JsonFieldReader.str(args, 'visual_effect_mode').toLowerCase();
        const normFx: string = rawFx === 'simple' ? 'off' : rawFx;
        if (['off', 'nebula', 'tide', 'aurora', 'orbit', 'bokeh', 'contours'].indexOf(normFx) >= 0) {
          next.visualEffectMode = normFx;
        }
      }
      if (args['panel_opacity_percent'] !== undefined) {
        const pct: number = Math.round(JsonFieldReader.num(args, 'panel_opacity_percent', 72));
        next.panelOpacityDelta = panelOpacityDeltaFromPercent(pct);
      }
      if (args['audio_route'] !== undefined) {
        const rawRoute: string = JsonFieldReader.str(args, 'audio_route').toLowerCase();
        let routeKind: AudioRouteKind = AudioRouteKind.SPEAKER;
        if (rawRoute === 'system' || rawRoute === 'system_default') {
          routeKind = AudioRouteKind.SYSTEM_DEFAULT;
        } else if (rawRoute === 'earpiece') {
          routeKind = AudioRouteKind.EARPIECE;
        } else if (rawRoute === 'bluetooth' || rawRoute === 'bluetooth_sco') {
          routeKind = AudioRouteKind.BLUETOOTH;
        } else if (rawRoute === 'wired' || rawRoute === 'wired_headset') {
          routeKind = AudioRouteKind.WIRED_HEADSET;
        } else if (rawRoute === 'nearlink') {
          routeKind = AudioRouteKind.NEARLINK;
        } else if (rawRoute === 'usb' || rawRoute === 'usb_audio') {
          routeKind = AudioRouteKind.USB_AUDIO;
        }
        this.meetingEngine.getAudioRouteController().selectRoute(routeKind);
      }
      if (args['share_privacy_shield'] !== undefined || args['share_quality_mode'] !== undefined) {
        const nextShare: ShareProtectionOptions = copyShareProtectionOptions(this.host.getShareOptions());
        if (args['share_privacy_shield'] !== undefined) {
          nextShare.privacyMode = JsonFieldReader.bool(args, 'share_privacy_shield', nextShare.privacyMode);
        }
        if (args['share_quality_mode'] !== undefined) {
          const rawQ: string = JsonFieldReader.str(args, 'share_quality_mode').toLowerCase();
          nextShare.highClarity = rawQ === 'clarity' || rawQ === 'high' || rawQ === '1440p';
        }
        this.host.updateShareOptions(nextShare);
      }
      await this.host.updateSettings(next);
      return JSON.stringify({ ok: true });
    }
    if (toolId === 'control_app_update') {
      const act: string = JsonFieldReader.str(args, 'action').trim();
      if (act === 'install' && this.host.isInMeeting()) {
        return JSON.stringify({ ok: false, error: AppStrings.get('tool_err_update_blocked_in_meeting') });
      }
      if (act === 'cancel') {
        this.host.cancelUpdateDownload();
      } else {
        this.host.triggerUpdateAction();
      }
      return JSON.stringify({ ok: true, action: act });
    }
    if (toolId === 'join_or_start_meeting') {
      const s: UserSettings = this.host.getSettings();
      const mode: string = JsonFieldReader.str(args, 'mode');
      const micOn: boolean = args['enable_microphone_on_join'] !== undefined
        ? JsonFieldReader.bool(args, 'enable_microphone_on_join', s.defaultMicOn)
        : s.defaultMicOn;
      const camOn: boolean = args['enable_camera_on_join'] !== undefined
        ? JsonFieldReader.bool(args, 'enable_camera_on_join', s.defaultCameraOn)
        : s.defaultCameraOn;
      if (mode === 'quick_meeting') {
        const quickTitle: string = JsonFieldReader.str(args, 'title');
        const quickDur: number = JsonFieldReader.num(args, 'duration_minutes', 60);
        const started: boolean = await onCreateImmediateMeeting(
          micOn,
          camOn,
          s.e2eeEnabled,
          '',
          quickTitle,
          quickDur
        );
        return JSON.stringify({ ok: started, title: quickTitle });
      }
      const meetingId: string = JsonFieldReader.str(args, 'meeting_id').trim();
      const pwd: string = JsonFieldReader.str(args, 'password');
      const joined: boolean = await onJoinMeeting(
        meetingId,
        pwd,
        micOn,
        camOn,
        s.e2eeEnabled,
        ''
      );
      return JSON.stringify({ ok: joined, meetingId: meetingId });
    }
    if (toolId === 'schedule_meeting' || toolId === 'update_scheduled_meeting') {
      const session: AuthSession | null = this.host.getSession();
      if (session === null) {
        return JSON.stringify({ ok: false, error: 'Authentication required.' });
      }
      const rawStartSec: number = JsonFieldReader.num(args, 'scheduled_time_seconds', 0);
      const rawStartStr: string = JsonFieldReader.str(args, 'start_time').trim();
      let explicitStartSec: number = rawStartSec > 0 ? Math.floor(rawStartSec) : 0;
      if (explicitStartSec <= 0 && rawStartStr.length > 0) {
        const parsedMs: number = Date.parse(rawStartStr);
        if (Number.isFinite(parsedMs) && parsedMs > 0) {
          explicitStartSec = Math.floor(parsedMs / 1000);
        } else {
          return JSON.stringify({ ok: false, error: `Invalid start_time: ${rawStartStr}` });
        }
      }
      const repeatUnit: string = JsonFieldReader.str(args, 'repeat_unit').trim();
      const repeatInterval: number = Math.max(0, JsonFieldReader.num(args, 'repeat_interval', 0));
      const repeatEndSec: number = Math.max(0, Math.floor(JsonFieldReader.num(args, 'repeat_end_seconds', 0)));
      const repeatTimes: number = Math.max(0, Math.floor(JsonFieldReader.num(args, 'repeat_times', 0)));
      const rawDays: Array<Object> = Array.isArray(args['repeat_days_of_week'])
        ? args['repeat_days_of_week'] as Array<Object>
        : [];
      const repeatDays: Array<number> = [];
      for (let i: number = 0; i < rawDays.length; i++) {
        const dv: number = Number(rawDays[i]);
        if (Number.isFinite(dv) && dv >= 1 && dv <= 7) {
          repeatDays.push(Math.floor(dv));
        }
      }

      if (toolId === 'schedule_meeting') {
        if (explicitStartSec <= 0) {
          return JSON.stringify({ ok: false, error: 'start_time / scheduled_time_seconds is required.' });
        }
        const title: string = JsonFieldReader.str(args, 'title', 'Cohavora Meeting').trim() || 'Cohavora Meeting';
        const durMin: number = Math.max(15, JsonFieldReader.num(args, 'duration_minutes', 60));
        const pwd: string = JsonFieldReader.str(args, 'password');
        const tz: string = JsonFieldReader.str(args, 'time_zone', 'Asia/Shanghai') || 'Asia/Shanghai';
        const repeat: string = JsonFieldReader.str(args, 'repeat_type', 'None') || 'None';
        const invitees: Array<string> = JsonFieldReader.strList(args, 'invitee_user_ids');
        const creatorInfo: Record<string, Object> = {};
        creatorInfo['title'] = title;
        creatorInfo['scheduledTime'] = explicitStartSec;
        creatorInfo['meetingDuration'] = durMin * 60;
        creatorInfo['password'] = pwd;
        creatorInfo['timeZone'] = tz;
        const setting: Record<string, Object> = {};
        setting['canParticipantsEnableCamera'] = true;
        setting['canParticipantsUnmuteMicrophone'] = true;
        setting['canParticipantsShareScreen'] = true;
        if (args['disable_camera_on_join'] !== undefined) {
          setting['disableCameraOnJoin'] = JsonFieldReader.bool(args, 'disable_camera_on_join', false);
        }
        if (args['disable_microphone_on_join'] !== undefined) {
          setting['disableMicrophoneOnJoin'] = JsonFieldReader.bool(args, 'disable_microphone_on_join', false);
        }
        if (args['allow_early_join'] !== undefined) {
          setting['canParticipantJoinMeetingEarly'] = JsonFieldReader.bool(args, 'allow_early_join', true);
        }
        const repeatInfo: Record<string, Object> = {};
        repeatInfo['endDate'] = repeatEndSec;
        repeatInfo['repeatTimes'] = repeatTimes;
        repeatInfo['repeatType'] = repeat;
        repeatInfo['uintType'] = repeatUnit;
        repeatInfo['interval'] = repeat.toLowerCase() === 'none' ? 0 : Math.max(1, repeatInterval);
        repeatInfo['repeatDaysOfWeek'] = repeatDays;
        const body: Record<string, Object> = {};
        body['creatorUserID'] = session.userId;
        body['creatorDefinedMeetingInfo'] = creatorInfo;
        body['setting'] = setting;
        body['repeatInfo'] = repeatInfo;
        if (invitees.length > 0) {
          body['inviteeUserIDs'] = invitees;
        }
        const res = await this.httpClient.postJson<boolean>(
          OpenMeetingEndpoints.BOOK_MEETING,
          body,
          (_r: Record<string, Object>) => true,
          '',
          this.host.getSettings().e2eeEnabled
        );
        await this.host.refreshCatalogForCopilot();
        return JSON.stringify({ ok: res.ok, title: title, error: res.ok ? undefined : res.errMsg });
      } else {
        const meetingId: string = JsonFieldReader.str(args, 'meeting_id').trim();
        if (meetingId.length === 0) {
          return JSON.stringify({ ok: false, error: 'meeting_id is required.' });
        }
        const body: Record<string, Object> = {};
        body['meetingID'] = meetingId;
        body['updatingUserID'] = session.userId;
        if (args['title'] !== undefined) {
          body['title'] = JsonFieldReader.str(args, 'title').trim();
        }
        if (explicitStartSec > 0) {
          body['scheduledTime'] = explicitStartSec;
        }
        if (args['duration_minutes'] !== undefined) {
          body['meetingDuration'] = Math.max(15, JsonFieldReader.num(args, 'duration_minutes', 60)) * 60;
        }
        if (args['password'] !== undefined) {
          body['password'] = JsonFieldReader.str(args, 'password');
        }
        if (args['time_zone'] !== undefined) {
          body['timeZone'] = JsonFieldReader.str(args, 'time_zone');
        }
        if (args['disable_camera_on_join'] !== undefined) {
          body['disableCameraOnJoin'] = JsonFieldReader.bool(args, 'disable_camera_on_join', false);
        }
        if (args['disable_microphone_on_join'] !== undefined) {
          body['disableMicrophoneOnJoin'] = JsonFieldReader.bool(args, 'disable_microphone_on_join', false);
        }
        if (args['allow_early_join'] !== undefined) {
          body['canParticipantJoinMeetingEarly'] = JsonFieldReader.bool(args, 'allow_early_join', true);
        }
        if (args['repeat_type'] !== undefined || repeatUnit.length > 0 || repeatInterval > 0 || repeatDays.length > 0) {
          const repeat: string = JsonFieldReader.str(args, 'repeat_type', 'None') || 'None';
          const repeatInfo: Record<string, Object> = {};
          repeatInfo['endDate'] = repeatEndSec;
          repeatInfo['repeatTimes'] = repeatTimes;
          repeatInfo['repeatType'] = repeat;
          repeatInfo['uintType'] = repeatUnit;
          repeatInfo['interval'] = repeat.toLowerCase() === 'none' ? 0 : Math.max(1, repeatInterval);
          repeatInfo['repeatDaysOfWeek'] = repeatDays;
          body['repeatInfo'] = repeatInfo;
        }
        if (args['invitee_user_ids'] !== undefined) {
          body['inviteeUserIDs'] = JsonFieldReader.strList(args, 'invitee_user_ids');
        }
        const res = await this.httpClient.postJson<boolean>(
          OpenMeetingEndpoints.UPDATE_MEETING,
          body,
          (_r: Record<string, Object>) => true
        );
        await this.host.refreshCatalogForCopilot();
        return JSON.stringify({ ok: res.ok, meetingId: meetingId, error: res.ok ? undefined : res.errMsg });
      }
    }
    if (toolId === 'cancel_scheduled_meeting') {
      const meetingId: string = JsonFieldReader.str(args, 'meeting_id').trim();
      await onCancelScheduledMeeting(meetingId);
      return JSON.stringify({ ok: true, meetingId: meetingId });
    }
    if (toolId === 'manage_contact_group') {
      const act: string = JsonFieldReader.str(args, 'action').trim();
      let groupId: string = JsonFieldReader.str(args, 'group_id').trim();
      const name: string = JsonFieldReader.str(args, 'name').trim();
      if (groupId.length === 0) {
        const curName: string = JsonFieldReader.str(args, 'current_name').trim().toLowerCase();
        const groups: Array<GroupInfo> = this.host.getDirectoryGroups();
        for (let i: number = 0; i < groups.length; i++) {
          if (groups[i].groupName.trim().toLowerCase() === curName) {
            groupId = groups[i].groupId;
            break;
          }
        }
      }
      const sortOrder: number = act === 'create'
        ? this.host.getDirectoryGroups().length + 1
        : JsonFieldReader.num(args, 'sort_order', 0);
      await this.host.manageContactGroup(act, groupId, name, sortOrder);
      return JSON.stringify({ ok: true, action: act, groupId: groupId });
    }
    if (toolId === 'update_contact_relation') {
      const targetId: string = JsonFieldReader.str(args, 'target_user_id').trim();
      const act: string = JsonFieldReader.str(args, 'action', 'update');
      if (act === 'remove') {
        await this.host.removeContactRelation(targetId);
      } else {
        if (args['is_favorite'] !== undefined) {
          await this.host.toggleStarredContact(targetId, JsonFieldReader.bool(args, 'is_favorite', false));
        }
        if (args['is_blocked'] !== undefined) {
          await this.host.updateContactBlocked(targetId, JsonFieldReader.bool(args, 'is_blocked', false));
        }
        if (args['remark'] !== undefined) {
          await this.host.updateContactRemark(targetId, JsonFieldReader.str(args, 'remark'));
        }
        if (args['group_ids'] !== undefined) {
          await this.host.updateContactGroups(targetId, JsonFieldReader.strList(args, 'group_ids'));
        }
      }
      return JSON.stringify({ ok: true, targetUserId: targetId });
    }
    if (toolId === 'manage_contact_request') {
      const act: string = JsonFieldReader.str(args, 'action').trim();
      if (act === 'send') {
        let targetId: string = JsonFieldReader.str(args, 'target_user_id').trim();
        const kw: string = JsonFieldReader.str(args, 'account_or_keyword').trim();
        if (targetId.length === 0 && kw.length > 0) {
          const found: Array<ContactUser> = await this.host.searchRemoteDirectory(kw);
          const kwLower: string = kw.toLowerCase();
          const exactMatches: Array<ContactUser> = [];
          for (let i: number = 0; i < found.length; i++) {
            const c = found[i];
            if (
              (c.account ?? '').toLowerCase() === kwLower ||
              c.email.toLowerCase() === kwLower ||
              c.nickname.toLowerCase() === kwLower
            ) {
              exactMatches.push(c);
            }
          }
          const candidates: Array<ContactUser> = exactMatches.length > 0 ? exactMatches : found;
          if (candidates.length === 0) {
            return JSON.stringify({ ok: false, error: `No user matched keyword: ${kw}` });
          }
          if (candidates.length > 1) {
            return JSON.stringify({ ok: false, error: `Multiple users matched keyword: ${kw}` });
          }
          targetId = candidates[0].userId;
        }
        const sess: AuthSession | null = this.host.getSession();
        if (sess !== null && targetId === sess.userId) {
          return JSON.stringify({ ok: false, error: 'Cannot send a contact request to yourself.' });
        }
        const friends: Array<ContactUser> = this.host.getDirectoryFriends();
        for (let i: number = 0; i < friends.length; i++) {
          if (friends[i].userId === targetId) {
            return JSON.stringify({ ok: false, error: 'User is already in your contacts.' });
          }
        }
        await this.host.sendFriendRequest(targetId, JsonFieldReader.str(args, 'greeting'));
        return JSON.stringify({ ok: true, action: act, targetUserId: targetId });
      } else {
        let reqId: string = JsonFieldReader.str(args, 'request_id').trim();
        if (reqId.length === 0) {
          const fromUserId: string = JsonFieldReader.str(args, 'from_user_id').trim();
          const reqs: Array<FriendRequestItem> = this.host.getDirectoryFriendRequests();
          for (let i: number = 0; i < reqs.length; i++) {
            if (reqs[i].fromUserId === fromUserId) {
              reqId = reqs[i].requestId;
              break;
            }
          }
        }
        if (reqId.length === 0) {
          return JSON.stringify({ ok: false, error: 'request_id not found.' });
        }
        await this.host.respondFriendRequest(reqId, act === 'accept');
        return JSON.stringify({ ok: true, action: act, requestId: reqId });
      }
    }
    if (toolId === 'update_my_profile') {
      const cur: UserProfile | null = this.host.getProfile();
      const nick: string = args['nickname'] !== undefined
        ? JsonFieldReader.str(args, 'nickname')
        : (cur !== null ? cur.nickname : '');
      const email: string = args['email'] !== undefined
        ? JsonFieldReader.str(args, 'email')
        : (cur !== null ? cur.email : '');
      const phone: string = args['phone'] !== undefined
        ? JsonFieldReader.str(args, 'phone')
        : (cur !== null ? cur.phoneNumber : '');
      const sig: string = args['signature'] !== undefined
        ? JsonFieldReader.str(args, 'signature')
        : (args['bio'] !== undefined
            ? JsonFieldReader.str(args, 'bio')
            : (cur !== null && cur.signature !== undefined ? cur.signature : ''));
      const ok: boolean = await this.host.updateUserProfile(nick, email, phone, sig);
      return JSON.stringify({ ok: ok });
    }
    if (toolId === 'call_contact') {
      const targetId: string = JsonFieldReader.str(args, 'target_user_id').trim();
      if (targetId.length === 0) {
        return JSON.stringify({ ok: false, error: 'target_user_id is required' });
      }
      const friends: Array<ContactUser> = this.host.getDirectoryFriends();
      for (let i: number = 0; i < friends.length; i++) {
        if (friends[i].userId === targetId && friends[i].isBlocked === true) {
          return JSON.stringify({ ok: false, error: AppStrings.get('tool_err_call_blocked_contact') });
        }
      }
      const mediaRaw: string = JsonFieldReader.str(args, 'media_type', 'video');
      const callType: CallType = parseCallTypeWire(mediaRaw);
      if (callType === CallType.UNKNOWN) {
        return JSON.stringify({ ok: false, error: AppStrings.get('call_unsupported') });
      }
      if (this.host.isInMeeting()) {
        const invited: boolean = await this.host.inviteContactToCurrentMeeting(
          targetId,
          callType === CallType.AUDIO ? 'audio' : 'video'
        );
        return JSON.stringify({
          ok: invited,
          mode: 'meeting_invite',
          mediaType: callType === CallType.AUDIO ? 'audio' : 'video',
          targetUserId: targetId
        });
      }
      const rawDisplay: string = JsonFieldReader.str(args, 'display_name').trim();
      const resolvedName: string = rawDisplay.length > 0
        ? rawDisplay
        : (this.host.resolveDirectoryDisplayName(targetId) || targetId);
      const started: boolean = await this.host.startDirectCall(targetId, resolvedName, callType);
      return JSON.stringify({
        ok: started,
        mode: 'direct_call',
        callType: callType === CallType.AUDIO ? 'audio' : 'video',
        targetUserId: targetId,
        displayName: resolvedName
      });
    }
    return JSON.stringify({ error: `Unsupported write tool: ${toolId}` });
  }
}
