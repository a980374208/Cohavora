// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { bundleManager, common } from '@kit.AbilityKit';
import { window } from '@kit.ArkUI';
import { http } from '@kit.NetworkKit';
import { notificationManager } from '@kit.NotificationKit';
import { voipCall } from '@kit.CallServiceKit';
import { preferences } from '@kit.ArkData';
import { JSON, util } from '@kit.ArkTS';
import { fileIo as fs } from '@kit.CoreFileKit';
import { i18n } from '@kit.LocalizationKit';
import {
  APP_LANGUAGE_STORAGE_KEY,
  AiAgentProfile,
  AiCaptionDisplayMode,
  AiChatMode,
  AiKeyEndpointMismatch,
  AiKeyEndpointMismatchKind,
  AiKeyEndpointMismatchSeverity,
  AiProtocolDialect,
  AiSecretStoragePolicy,
  AiSpeechProfile,
  AiSpeechSourceMode,
  AiTranslationWorkingMode,
  AiVoiceInputMode,
  AppLanguage,
  AppStrings,
  AppUpdateCheckPhase,
  AppUpdateUiState,
  AppearanceMode,
  AuthSession,
  CallInviteMessage,
  CallPhase,
  CallSession,
  CallType,
  CohavoraLazyDataSource,
  ContactDirectorySnapshot,
  ContactPresenceEntry,
  ContactPresenceSnapshot,
  ContactUser,
  CopilotContextChipKind,
  CopilotConversationUiState,
  CopilotImageAttachment,
  CopilotMessageUi,
  CopilotProbeResultUi,
  CopilotSlashCommand,
  FriendRequestItem,
  GroupInfo,
  IncomingCallBannerState,
  MAX_AI_PROFILES,
  MAX_COPILOT_IMAGES_PER_MESSAGE,
  MediaIntentOutcome,
  MeetingMinutesSource,
  MeetingOrientationPolicy,
  MeetingRecordItem,
  MeetingRecordStatus,
  MeetingScheduleCatalog,
  MeetingUiState,
  MeetingWindowOrientationMode,
  OrgDepartment,
  OrgMember,
  OrgTreeLazyModel,
  OrgTreeModel,
  ParticipantRole,
  PipPolicy,
  QosMetricsSnapshot,
  RemoteControlSessionState,
  SavedMeetingMinutesItem,
  ScheduledMeetingItem,
  UserPresenceStatus,
  UserProfile,
  UserSettings,
  VideoCodecPreference,
  VideoEncoderMode,
  VideoQualityPreset,
  VoiceInputPhase,
  VoiceInputTarget,
  VoiceInputUiState,
  cloneAiAgentProfile,
  cloneAiSpeechProfile,
  copyUserSettings,
  createDefaultAiAgentProfile,
  createDefaultAiSpeechProfile,
  createDefaultUserSettings,
  createEmptyMeetingCatalog,
  createEmptyOrgTree,
  createEmptyQosSnapshot,
  createIdleAppUpdateUiState,
  createIdleCallSession,
  createIdleCopilotConversationState,
  createIdleVoiceInputState,
  createInitialMeetingUiState,
  normalizeVideoCodecPreference,
  resolveSpeechProfileForRuntime
} from 'core_model';
import {
  BusinessNativeBridge,
  KernelCapabilitySummary,
  KernelInfoProvider,
  KernelNativeBridge,
  KernelVideoEncoderPreference,
  NativeCallInviteSnapshot,
  NativeE2eeStatus,
  NativeXComponentMetrics
} from 'core_kernel';
import { CohavoraTheme } from 'core_designsystem';
import {
  AiSecretStore,
  AiSessionHistoryStore,
  AppSettingsStore,
  AccountScope,
  ContactSnapshotCache,
  CredentialStore,
  LoginPrefs,
  PersistedCopilotHistory,
  PersistedCopilotSession as StorageCopilotSession,
  ScopedContactsCacheEntry,
  removeChatProfileAndCleanRefs
} from 'core_storage';
import {
  AgentTokenResult,
  CallInviteCoordinatorBridge,
  CredentialRejection,
  DeptMembersPageResult,
  EventStreamConnectionState,
  JsonFieldReader,
  LiveKitJoinCredentials,
  MeetingCatalogCoordinatorBridge,
  MeetingNetworkBoostController,
  OpenMeetingEndpoints,
  OpenMeetingHttpClient,
  OpenMeetingJsonParsers,
  PresenceWatchCoordinatorBridge,
  ServiceEndpointEvaluation,
  ServiceEndpointPolicy,
  UserEventStreamClient,
  UserStreamEvent,
  UserStreamEventKind
} from 'core_network';
import {
  AiImageAttachmentProcessor,
  AiMeetingMinutes,
  AiModelCapabilitiesResolver,
  AiModelCatalogClient,
  AiModelListResult,
  AiStreamingTransport,
  AssistantHostExecutor,
  AssistantMediaDeviceEntry,
  AssistantMediaDeviceSummary,
  AssistantVoiceInputController,
  AudioRouteKind,
  CrashEvidenceStore,
  DiagnosticsSupport,
  MeetingAssistantSession,
  MeetingMinutesHistoryStore,
  MeetingRoomEngine,
  ModerationCommandType,
  OhosFileExporter,
  PersistedCopilotSession as MediaCopilotSession,
  PersistedCopilotState,
  StreamCancelHandle,
  StructuredMeetingMinutes,
  detectKeyEndpointMismatch,
  resolveSharePresetOptions
} from 'core_media';
import {
  ShareProtectionOptions,
  copyShareProtectionOptions,
  createDefaultShareProtectionOptions
} from 'feature_share';
import {
  ContactsCallbacks
} from 'feature_contacts';
import { HomeCallbacks } from 'feature_home';
import { AuthBiometricHelper, BiometricTokenResult, LoginCallbacks } from 'feature_auth';
import {
  AiSettingsProfileScope,
  AiSettingsSubTab,
  SettingsCallbacks,
  SettingsNavRequest,
  SettingsPage,
  SettingsShareProtectionConfig,
  activeChatProfile,
  activeSpeechProfile,
  createIdleCopilotProbeResult,
  effectiveChatProfiles,
  effectiveSpeechProfiles
} from 'feature_settings';
import {
  AUTOMATION_SUB_AUTH,
  AUTOMATION_SUB_E2EE,
  AUTOMATION_SUB_GENERAL,
  AUTOMATION_SUB_SESSION_LIFECYCLE,
  AUTOMATION_SUB_TRACKS,
  AutomationWsHost
} from './AutomationWsHost';
import { CallNotificationController } from './CallNotificationController';
import { CallRingtonePlayer } from './CallRingtonePlayer';
import {
  COHAVORA_APP_FOREGROUND_KEY,
  EntryAbilityWantCommand,
  EntryHostListener,
  EntryRuntimeBridge
} from './EntryRuntimeBridge';
import { EntryStrings } from './EntryStrings';
import { MeetingContinuousTask } from './MeetingContinuousTask';
import { DEFAULT_UPDATE_PUBKEY_HEX, OhosUpdateController } from './OhosUpdateController';
import { PipAndSubWindowController } from './PipAndSubWindowController';
import {
  PUSH_WAKE_TYPE_CALL_CANCELLED,
  PUSH_WAKE_TYPE_CALL_ENDED,
  PUSH_WAKE_TYPE_CALL_INCOMING,
  PUSH_WAKE_TYPE_CALL_TIMEOUT,
  PushRegistrationStore,
  PushWakeSignal,
  isPushWakeSignalExpired
} from './PushRegistrationStore';
import { ScreenShareFloatingController } from './ScreenShareFloatingController';

function createEmptyContactDirectory(): ContactDirectorySnapshot {
  return {
    friends: [],
    friendRequests: [],
    groups: [],
    syncedAtMs: 0
  };
}

export enum AppSecondaryRoute {
  NONE = 'none',
  SHARE_CONSOLE = 'share_console',
  WHITEBOARD = 'whiteboard',
  ANNOTATION = 'annotation'
}

export interface SessionUiSnapshot {
  initialized: boolean;
  session: AuthSession | null;
  profile: UserProfile | null;
  savedAccount: string;
  hasSavedToken: boolean;
  biometricAvailable: boolean;
  biometricProtected: boolean;
  rememberAccount: boolean;
  autoLogin: boolean;
  regUrl: string;
  authBusy: boolean;
  authError: string;
  authInfo: string;
  settings: UserSettings;
  activeTab: string;
  activeRoute: AppSecondaryRoute;
  settingsInSubPage: boolean;
  settingsNavRequest: SettingsNavRequest | null;
  settingsResetToRootNonce: number;
  catalog: MeetingScheduleCatalog;
  directory: ContactDirectorySnapshot;
  presence: ContactPresenceSnapshot;
  contactSearchQuery: string;
  contactsBusy: boolean;
  inMeeting: boolean;
  pipActive: boolean;
  meetingState: MeetingUiState;
  shareOptions: ShareProtectionOptions;
  landscapeShareRequested: boolean;
  incomingBanner: IncomingCallBannerState | null;
  callSession: CallSession | null;
  callRoomHandle: number;
  callMicOn: boolean;
  callSpeakerOn: boolean;
  callCamOn: boolean;
  updateState: AppUpdateUiState;
  statusBannerText: string;
  disconnectNoticeMessage: string;
  appVersion: string;
  copilotMessages: Array<CopilotMessageUi>;
  copilotBusy: boolean;
  copilotConversationState: CopilotConversationUiState;
  copilotEndpointConfigured: boolean;
  copilotProfileSummary: string;
  copilotPendingImages: Array<CopilotImageAttachment>;
  voiceInputState: VoiceInputUiState;
  hasChatSecret: boolean;
  hasSpeechSecret: boolean;
  savedChatKeyMismatch: AiKeyEndpointMismatch | null;
  chatProbeResult: CopilotProbeResultUi;
  speechProbeResult: CopilotProbeResultUi;
  minutesGenerating: boolean;
  minutesErrorText: string;
  minutesSourceLabel: string;
  catalogLoading: boolean;
  actionBusy: boolean;
  reopenLobbyCopilotNonce: number;
  reopenMeetingCopilotNonce: number;
  shareAutoLaunchNonce: number;
  savedMinutesList: Array<SavedMeetingMinutesItem>;
  openMinutesHistorySignal: number;
}

const ENTRY_PREFS_NAME: string = 'cohavora_entry_host';
const KEY_SAVED_ACCOUNT: string = 'saved_account';
const KEY_SAVED_REG_URL: string = 'saved_reg_url';
const KEY_SHARE_SKIP: string = 'share_skip_prompt';
const KEY_SHARE_AUDIO: string = 'share_system_audio';
const KEY_SHARE_PRIVACY: string = 'share_privacy_shield';
const KEY_SHARE_CALL_PROTECT: string = 'share_call_protect';
const KEY_SHARE_FLOATING: string = 'share_floating_bar';
const KEY_SHARE_CLARITY: string = 'share_high_clarity';
const KEY_LOCAL_E2EE_KEY: string = 'local_e2ee_passphrase';
const DEFAULT_APP_VERSION_NAME: string = '1.0.0';
const DEFAULT_APP_VERSION_CODE: number = 1000000;

export interface SessionUiPatch {
  initialized?: boolean;
  session?: AuthSession | null;
  profile?: UserProfile | null;
  savedAccount?: string;
  hasSavedToken?: boolean;
  biometricAvailable?: boolean;
  biometricProtected?: boolean;
  rememberAccount?: boolean;
  autoLogin?: boolean;
  regUrl?: string;
  authBusy?: boolean;
  authError?: string;
  authInfo?: string;
  settings?: UserSettings;
  activeTab?: string;
  activeRoute?: AppSecondaryRoute;
  settingsInSubPage?: boolean;
  settingsNavRequest?: SettingsNavRequest | null;
  settingsResetToRootNonce?: number;
  catalog?: MeetingScheduleCatalog;
  directory?: ContactDirectorySnapshot;
  presence?: ContactPresenceSnapshot;
  contactSearchQuery?: string;
  contactsBusy?: boolean;
  inMeeting?: boolean;
  pipActive?: boolean;
  meetingState?: MeetingUiState;
  shareOptions?: ShareProtectionOptions;
  landscapeShareRequested?: boolean;
  incomingBanner?: IncomingCallBannerState | null;
  callSession?: CallSession | null;
  callRoomHandle?: number;
  callMicOn?: boolean;
  callSpeakerOn?: boolean;
  callCamOn?: boolean;
  updateState?: AppUpdateUiState;
  statusBannerText?: string;
  disconnectNoticeMessage?: string;
  appVersion?: string;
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
  catalogLoading?: boolean;
  actionBusy?: boolean;
  reopenLobbyCopilotNonce?: number;
  reopenMeetingCopilotNonce?: number;
  shareAutoLaunchNonce?: number;
  savedMinutesList?: Array<SavedMeetingMinutesItem>;
  openMinutesHistorySignal?: number;
}

export class AppSessionController implements EntryHostListener, AssistantHostExecutor {
  private static instance: AppSessionController | null = null;

  public static getOrCreate(context: common.UIAbilityContext): AppSessionController {
    if (AppSessionController.instance === null) {
      AppSessionController.instance = new AppSessionController(context);
    }
    return AppSessionController.instance;
  }

  public static getExisting(): AppSessionController | null {
    return AppSessionController.instance;
  }

  public requestRoomKey: ((label: string) => Promise<string>) | null = null;
  private readonly context: common.UIAbilityContext;
  private readonly hostPrefs: preferences.Preferences;
  private readonly settingsStore: AppSettingsStore;
  private readonly aiSecretStore: AiSecretStore;
  private readonly aiHistoryStore: AiSessionHistoryStore;
  private readonly credentialStore: CredentialStore;
  private readonly contactsCache: ContactSnapshotCache;
  private readonly httpClient: OpenMeetingHttpClient;
  private readonly eventStream: UserEventStreamClient = new UserEventStreamClient();
  private readonly meetingEngine: MeetingRoomEngine;
  private activeCallId: string = '';
  private readonly ringtonePlayer: CallRingtonePlayer;
  private readonly callNotification: CallNotificationController;
  private readonly continuousTask: MeetingContinuousTask;
  private readonly pipAndSubWindow: PipAndSubWindowController;
  private readonly pushStore: PushRegistrationStore;
  private readonly shareFloatingController: ScreenShareFloatingController;
  private readonly updateController: OhosUpdateController = new OhosUpdateController();
  private readonly networkBoost: MeetingNetworkBoostController = new MeetingNetworkBoostController();
  private lastMicTaskMuted: boolean = false;
  private lastShareTaskActive: boolean = false;
  private lastReportedCallActiveId: string = '';
  private lastReportedCallAudioMicOn: boolean | null = null;
  private lastReportedCallAudioSpeakerOn: boolean | null = null;
  private systemVoipUiCallId: string = '';
  private readonly automationHost: AutomationWsHost = new AutomationWsHost();
  private readonly assistantSession: MeetingAssistantSession = new MeetingAssistantSession();
  private readonly minutesHistoryStore: MeetingMinutesHistoryStore = new MeetingMinutesHistoryStore();
  private latestOrgTree: OrgTreeModel = createEmptyOrgTree();

  private callCoordinator: CallInviteCoordinatorBridge | null = null;
  private catalogCoordinator: MeetingCatalogCoordinatorBridge | null = null;
  private presenceCoordinator: PresenceWatchCoordinatorBridge | null = null;

  public readonly scheduleDataSource: CohavoraLazyDataSource<ScheduledMeetingItem> =
    new CohavoraLazyDataSource<ScheduledMeetingItem>();
  public readonly historyDataSource: CohavoraLazyDataSource<MeetingRecordItem> =
    new CohavoraLazyDataSource<MeetingRecordItem>();
  public readonly contactsDataSource: CohavoraLazyDataSource<ContactUser> =
    new CohavoraLazyDataSource<ContactUser>();
  public readonly friendRequestsDataSource: CohavoraLazyDataSource<FriendRequestItem> =
    new CohavoraLazyDataSource<FriendRequestItem>();
  public readonly starredDataSource: CohavoraLazyDataSource<ContactUser> =
    new CohavoraLazyDataSource<ContactUser>();
  public readonly orgTreeModel: OrgTreeLazyModel = new OrgTreeLazyModel();

  private starredIds: Set<string> = new Set<string>();
  private snapshot: SessionUiSnapshot;
  private listeners: Array<(snap: SessionUiSnapshot) => void> = [];
  private settingsBackHandler: (() => boolean) | null = null;
  private appInForeground: boolean = true;
  private bootstrapped: boolean = false;
  private authRevision: number = 0;
  private lastSyncedMeetingId: string = '';
  private lastSyncedMeetingTitle: string = '';
  private lastSyncedMeetingConnected: boolean = false;
  private lastSyncedScreenShareEnabled: boolean = false;
  private lastSyncedScreenSharePaused: boolean = false;
  private lastSyncedShareContentVisible: boolean = true;
  private lastSyncedCanParticipantsShare: boolean = true;
  private lastShareElapsedMs: number = 0;
  private pendingWirelessShareNonce: number = 0;
  private historySaveTimerId: number = -1;
  private callerBeforeAiSettings: 'lobby' | 'meeting' | null = null;
  private readonly voiceInputController: AssistantVoiceInputController;
  private voiceInputUnsub: (() => void) | null = null;
  private autoMinutesDebounceTimerId: number = -1;
  private autoMinutesCancelHandle: StreamCancelHandle | null = null;
  private autoMinutesInFlight: boolean = false;
  private lastAutoMinutesContentCount: number = 0;
  private lastAutoMinutesMeetingId: string = '';
  private notificationPromptAttempted: boolean = false;
  private lastPushWakeSignature: string = '';
  private lastPushWakeAtMs: number = 0;
  private activeChatProbeReq: http.HttpRequest | null = null;
  private activeSpeechProbeReq: http.HttpRequest | null = null;
  private chatProbeEpoch: number = 0;
  private speechProbeEpoch: number = 0;
  private lastSyncedActiveShareParticipantId: string = '';
  private lastSyncedActiveShareTrackSid: string = '';
  private lastSyncedLocalIdentity: string = '';
  private lastSyncedMicEnabled: boolean = false;
  private lastSyncedInMeeting: boolean = false;
  private lastSyncedReconnecting: boolean = false;
  private cachedAccountScope: AccountScope | null = null;
  private pendingSinceSeq: number = 0;
  private lastFlushedSinceSeq: number = 0;
  private sinceSeqFlushTimerId: number = -1;
  private contactSearchTimerId: number = -1;
  private inFlightContactsRefresh: Promise<void> | null = null;
  private inFlightContactsRev: number = -1;
  private runtimeVersionName: string = DEFAULT_APP_VERSION_NAME;
  private runtimeVersionCode: number = DEFAULT_APP_VERSION_CODE;

  private constructor(context: common.UIAbilityContext) {
    this.context = context;
    const opts: preferences.Options = { name: ENTRY_PREFS_NAME };
    this.hostPrefs = preferences.getPreferencesSync(context, opts);
    this.settingsStore = AppSettingsStore.getShared(context);
    this.aiSecretStore = AiSecretStore.getShared(context);
    this.aiHistoryStore = AiSessionHistoryStore.getShared(context);
    this.credentialStore = new CredentialStore(context);
    this.contactsCache = new ContactSnapshotCache(context);

    this.httpClient = new OpenMeetingHttpClient(
      (authRev: number) => {
        if (authRev === this.httpClient.currentAuthRevision()) {
          this.handleSessionRevoked(AppStrings.get('auth_token_expired'));
        }
      },
      (authRev: number, rejection: CredentialRejection) => {
        if (authRev === this.httpClient.currentAuthRevision()) {
          this.handleSessionRevoked(String(rejection));
        }
      }
    );

    this.meetingEngine = new MeetingRoomEngine(context);
    this.ringtonePlayer = new CallRingtonePlayer(context);
    this.callNotification = new CallNotificationController(context);
    this.continuousTask = new MeetingContinuousTask(context);
    this.pipAndSubWindow = new PipAndSubWindowController(context);
    this.pushStore = new PushRegistrationStore(context);
    this.shareFloatingController = new ScreenShareFloatingController(context);
    this.voiceInputController = new AssistantVoiceInputController(
      context,
      (tap: ((pcm16k: ArrayBuffer) => void) | null) => {
        this.meetingEngine.setVoiceInputPcmTap(tap);
      }
    );

    const initialSettings: UserSettings = this.settingsStore.load();
    const initialShare: ShareProtectionOptions = this.loadShareOptions();
    try {
      const bInfo = bundleManager.getBundleInfoForSelfSync(bundleManager.BundleFlag.GET_BUNDLE_INFO_DEFAULT);
      if (bInfo.versionName && bInfo.versionName.length > 0) {
        this.runtimeVersionName = bInfo.versionName;
      }
      if (bInfo.versionCode > 0) {
        this.runtimeVersionCode = bInfo.versionCode;
      }
    } catch (_bErr) {
    }

    this.snapshot = {
      initialized: false,
      session: null,
      profile: null,
      savedAccount: String(this.hostPrefs.getSync(KEY_SAVED_ACCOUNT, '')),
      hasSavedToken: false,
      biometricAvailable: false,
      biometricProtected: false,
      rememberAccount: true,
      autoLogin: true,
      regUrl: String(this.hostPrefs.getSync(KEY_SAVED_REG_URL, '')),
      authBusy: false,
      authError: '',
      authInfo: '',
      settings: initialSettings,
      activeTab: 'home',
      activeRoute: AppSecondaryRoute.NONE,
      settingsInSubPage: false,
      settingsNavRequest: null,
      settingsResetToRootNonce: 0,
      catalog: createEmptyMeetingCatalog(),
      directory: createEmptyContactDirectory(),
      presence: new ContactPresenceSnapshot(),
      contactSearchQuery: '',
      contactsBusy: false,
      inMeeting: false,
      pipActive: false,
      meetingState: createInitialMeetingUiState(),
      shareOptions: initialShare,
      landscapeShareRequested: false,
      incomingBanner: null,
      callSession: null,
      callRoomHandle: 0,
      callMicOn: true,
      callSpeakerOn: true,
      callCamOn: true,
      updateState: createIdleAppUpdateUiState(),
      statusBannerText: '',
      disconnectNoticeMessage: '',
      appVersion: this.runtimeVersionName,
      copilotMessages: [],
      copilotBusy: false,
      copilotConversationState: createIdleCopilotConversationState(),
      copilotEndpointConfigured: false,
      copilotProfileSummary: '',
      copilotPendingImages: [],
      voiceInputState: createIdleVoiceInputState(),
      hasChatSecret: false,
      hasSpeechSecret: false,
      savedChatKeyMismatch: null,
      chatProbeResult: createIdleCopilotProbeResult(),
      speechProbeResult: createIdleCopilotProbeResult(),
      minutesGenerating: false,
      minutesErrorText: '',
      minutesSourceLabel: '',
      catalogLoading: false,
      actionBusy: false,
      reopenLobbyCopilotNonce: 0,
      reopenMeetingCopilotNonce: 0,
      shareAutoLaunchNonce: 0,
      savedMinutesList: this.minutesHistoryStore.load(context.filesDir),
      openMinutesHistorySignal: 0
    };

    const fgVal: boolean | undefined = AppStorage.get<boolean>(COHAVORA_APP_FOREGROUND_KEY);
    this.appInForeground = fgVal !== undefined ? fgVal : true;

    this.pushStore.onWakeSignal = (signal: PushWakeSignal) => {
      this.handlePushWakeSignal(signal).catch(() => {});
    };
    this.bindCallDeclineReceiver();

    this.wireEngineCallbacks();
    this.wireVoipUiEvents();
    this.voiceInputUnsub = this.voiceInputController.subscribe((st: VoiceInputUiState) => {
      this.patchSnapshot({ voiceInputState: st });
    });
    this.assistantSession.setListener((msgs: Array<CopilotMessageUi>, busy: boolean) => {
      this.patchSnapshot({
        copilotMessages: msgs,
        copilotBusy: busy
      });
    });
    this.assistantSession.setConversationListener((convState: CopilotConversationUiState) => {
      this.patchSnapshot({
        copilotConversationState: convState,
        copilotBusy: convState.streaming
      });
    });
    this.assistantSession.setPersistenceListener((_state: PersistedCopilotState) => {
      this.scheduleAiHistorySave();
    });
    this.meetingEngine.setCaptionAgentCredRequester(
      async (meetingId: string, forceTakeover: boolean, targetLanguage: string): Promise<Record<string, Object> | null> => {
        const res = await this.httpClient.requestRoomCaptionAgent(meetingId, forceTakeover, targetLanguage);
        if (!res.ok || res.data === null) {
          return null;
        }
        const tok: AgentTokenResult = res.data;
        const out: Record<string, Object> = {};
        out['conflict'] = tok.conflict;
        if (tok.credentials !== null) {
          out['url'] = tok.credentials.livekitUrl;
          out['token'] = tok.credentials.livekitToken;
        }
        return out;
      }
    );
    this.meetingEngine.setParticipantNameResolver((identity: string): string => {
      return this.resolveDirectoryDisplayName(identity);
    });
    this.meetingEngine.setPreLeaveTranscriptHook((snap: MeetingUiState) => {
      this.autoSaveMeetingMinutesIfEnabled(snap);
    });
    EntryRuntimeBridge.setHostListener(this);
  }

  private viewportLayoutModeName: string = 'grid';
  private viewportPageIndex: number = 0;
  private viewportPageSize: number = 9;
  private lastAutomationCamEnabled: boolean = false;
  private lastAutomationE2eeEnabled: boolean = false;
  private lastAutomationE2eeStatus: string = '';

  private wireVoipUiEvents(): void {
    PushRegistrationStore.bindVoipCallUiEvents((info: voipCall.VoipCallUiEventInfo) => {
      const evt: voipCall.VoipCallUiEvent = info.voipCallUiEvent;
      if (
        evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_VOICE_ANSWER ||
        evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_VIDEO_ANSWER
      ) {
        if (info.callId.length > 0) {
          this.acceptIncomingCall(info.callId).catch(() => {});
        }
      } else if (evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_REJECT) {
        if (info.callId.length > 0) {
          this.declineIncomingCall(info.callId).catch(() => {});
        }
      } else if (evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_HANGUP) {
        this.hangupCall().catch(() => {});
      } else if (evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_MUTED) {
        if (this.meetingEngine.getState().micEnabled) {
          this.meetingEngine.toggleMicrophone(true).catch(() => {});
        }
      } else if (evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_UNMUTED) {
        if (!this.meetingEngine.getState().micEnabled) {
          this.meetingEngine.toggleMicrophone(true).catch(() => {});
        }
      } else if (evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_SPEAKER_ON) {
        if (!this.meetingEngine.getState().speakerEnabled) {
          this.meetingEngine.toggleSpeaker();
        }
      } else if (evt === voipCall.VoipCallUiEvent.VOIP_CALL_EVENT_SPEAKER_OFF) {
        if (this.meetingEngine.getState().speakerEnabled) {
          this.meetingEngine.toggleSpeaker();
        }
      }
    });
  }

  private wireEngineCallbacks(): void {
    this.meetingEngine.addStateListener((mState: MeetingUiState) => {
      const isDirectCall: boolean = this.activeCallId.length > 0;
      const nextInMeeting: boolean = mState.meetingId.length > 0 && !isDirectCall;

      if (isDirectCall) {
        const nextHandle: number = this.meetingEngine.getRoomHandle();
        let updatedSession: CallSession | null = this.snapshot.callSession;
        if (updatedSession !== null && mState.connected && updatedSession.phase === CallPhase.CONNECTING) {
          updatedSession = {
            callId: updatedSession.callId,
            roomName: updatedSession.roomName,
            livekitUrl: updatedSession.livekitUrl,
            livekitToken: updatedSession.livekitToken,
            e2eeRequired: updatedSession.e2eeRequired,
            peerUserId: updatedSession.peerUserId,
            peerNickname: updatedSession.peerNickname,
            peerFaceUrl: updatedSession.peerFaceUrl,
            callType: updatedSession.callType,
            phase: CallPhase.CONNECTED,
            isIncoming: updatedSession.isIncoming,
            startedAtMs: updatedSession.startedAtMs,
            connectedAtMs: Date.now(),
            endReason: ''
          };
          if (this.lastReportedCallActiveId !== updatedSession.callId) {
            this.lastReportedCallActiveId = updatedSession.callId;
            PushRegistrationStore.reportCallState(
              updatedSession.callId,
              voipCall.VoipCallState.VOIP_CALL_STATE_ACTIVE,
              updatedSession.callType === CallType.VIDEO
            ).catch(() => {});
          }
        }
        if (this.activeCallId.length > 0 && this.lastReportedCallAudioMicOn !== mState.micEnabled) {
          this.lastReportedCallAudioMicOn = mState.micEnabled;
          PushRegistrationStore.reportCallAudio(
            this.activeCallId,
            mState.micEnabled
              ? voipCall.CallAudioEvent.AUDIO_EVENT_UNMUTED
              : voipCall.CallAudioEvent.AUDIO_EVENT_MUTED
          ).catch(() => {});
        }
        if (this.activeCallId.length > 0 && this.lastReportedCallAudioSpeakerOn !== mState.speakerEnabled) {
          this.lastReportedCallAudioSpeakerOn = mState.speakerEnabled;
          PushRegistrationStore.reportCallAudio(
            this.activeCallId,
            mState.speakerEnabled
              ? voipCall.CallAudioEvent.AUDIO_EVENT_SPEAKER_ON
              : voipCall.CallAudioEvent.AUDIO_EVENT_SPEAKER_OFF
          ).catch(() => {});
        }
        const snap: SessionUiSnapshot = this.snapshot;
        const callChanged: boolean =
          snap.inMeeting !== false ||
          snap.callSession !== updatedSession ||
          snap.callRoomHandle !== nextHandle ||
          snap.callMicOn !== mState.micEnabled ||
          snap.callSpeakerOn !== mState.speakerEnabled ||
          snap.callCamOn !== mState.cameraEnabled ||
          mState.screenShareEnabled !== this.lastSyncedScreenShareEnabled ||
          mState.activeShareParticipantId !== this.lastSyncedActiveShareParticipantId;
        if (!callChanged) {
          return;
        }
        this.lastSyncedScreenShareEnabled = mState.screenShareEnabled;
        this.lastSyncedActiveShareParticipantId = mState.activeShareParticipantId;
        this.patchSnapshot({
          inMeeting: false,
          callSession: updatedSession,
          callRoomHandle: nextHandle,
          callMicOn: mState.micEnabled,
          callSpeakerOn: mState.speakerEnabled,
          callCamOn: mState.cameraEnabled
        });
        this.syncMeetingAndCallPlatformState();
        return;
      }

      const prevConnected: boolean = this.lastSyncedMeetingConnected;
      const prevShare: boolean = this.lastSyncedScreenShareEnabled;
      const prevPaused: boolean = this.lastSyncedScreenSharePaused;
      const prevContentVisible: boolean = this.lastSyncedShareContentVisible;
      const prevCanShare: boolean = this.lastSyncedCanParticipantsShare;
      const prevMic: boolean = this.lastSyncedMicEnabled;
      const prevCam: boolean = this.lastAutomationCamEnabled;
      const prevE2eeEnabled: boolean = this.lastAutomationE2eeEnabled;
      const prevE2eeStatus: string = this.lastAutomationE2eeStatus;
      const prevInMeeting: boolean = this.lastSyncedInMeeting;
      const prevReconnecting: boolean = this.lastSyncedReconnecting;

      const changed: boolean =
        mState.meetingId !== this.lastSyncedMeetingId ||
        mState.title !== this.lastSyncedMeetingTitle ||
        mState.connected !== prevConnected ||
        mState.screenShareEnabled !== prevShare ||
        mState.screenSharePaused !== prevPaused ||
        mState.screenShareCapturedContentVisible !== prevContentVisible ||
        mState.canParticipantsShareScreen !== prevCanShare ||
        mState.activeShareParticipantId !== this.lastSyncedActiveShareParticipantId ||
        mState.activeShareTrackSid !== this.lastSyncedActiveShareTrackSid ||
        mState.localIdentity !== this.lastSyncedLocalIdentity ||
        mState.micEnabled !== prevMic ||
        mState.cameraEnabled !== prevCam ||
        mState.e2eeEnabled !== prevE2eeEnabled ||
        mState.e2eeStatusText !== prevE2eeStatus ||
        nextInMeeting !== prevInMeeting ||
        mState.reconnecting !== prevReconnecting;
      if (nextInMeeting && mState.connected && this.snapshot.settings.copilotAutoMinutes) {
        const curCount: number = mState.transcripts.length + mState.chatMessages.length;
        if (mState.meetingId !== this.lastAutoMinutesMeetingId) {
          this.lastAutoMinutesMeetingId = mState.meetingId;
          this.lastAutoMinutesContentCount = 0;
        }
        if (curCount > 0 && curCount > this.lastAutoMinutesContentCount) {
          this.lastAutoMinutesContentCount = curCount;
          this.scheduleAutoMeetingMinutesRefresh(mState);
        }
      } else if (!nextInMeeting) {
        this.lastAutoMinutesMeetingId = '';
        this.lastAutoMinutesContentCount = 0;
        if (this.autoMinutesDebounceTimerId >= 0) {
          clearTimeout(this.autoMinutesDebounceTimerId);
          this.autoMinutesDebounceTimerId = -1;
        }
      }

      if (!changed) {
        return;
      }
      this.lastSyncedMeetingId = mState.meetingId;
      this.lastSyncedMeetingTitle = mState.title;
      this.lastSyncedMeetingConnected = mState.connected;
      this.lastSyncedScreenShareEnabled = mState.screenShareEnabled;
      this.lastSyncedScreenSharePaused = mState.screenSharePaused;
      this.lastSyncedShareContentVisible = mState.screenShareCapturedContentVisible;
      this.lastSyncedCanParticipantsShare = mState.canParticipantsShareScreen;
      this.lastSyncedActiveShareParticipantId = mState.activeShareParticipantId;
      this.lastSyncedActiveShareTrackSid = mState.activeShareTrackSid;
      this.lastSyncedLocalIdentity = mState.localIdentity;
      this.lastSyncedMicEnabled = mState.micEnabled;
      this.lastSyncedInMeeting = nextInMeeting;
      this.lastSyncedReconnecting = mState.reconnecting;
      this.lastAutomationCamEnabled = mState.cameraEnabled;
      this.lastAutomationE2eeEnabled = mState.e2eeEnabled;
      this.lastAutomationE2eeStatus = mState.e2eeStatusText;

      if (!mState.screenShareEnabled && prevShare) {
        this.lastShareElapsedMs = 0;
      } else if (
        mState.screenShareEnabled &&
        (mState.screenSharePaused !== prevPaused || mState.screenShareCapturedContentVisible !== prevContentVisible)
      ) {
        this.shareFloatingController.updateState(
          mState.screenSharePaused,
          Math.floor(this.lastShareElapsedMs / 1000),
          mState.screenShareCapturedContentVisible
        );
      }

      const consumeShareNonce: number =
        nextInMeeting && mState.connected && this.pendingWirelessShareNonce > 0
          ? this.pendingWirelessShareNonce
          : 0;
      if (consumeShareNonce > 0) {
        this.pendingWirelessShareNonce = 0;
      }

      this.patchSnapshot({
        meetingState: mState,
        inMeeting: nextInMeeting,
        callRoomHandle: 0,
        activeRoute: consumeShareNonce > 0 ? AppSecondaryRoute.SHARE_CONSOLE : undefined,
        shareAutoLaunchNonce: consumeShareNonce > 0 ? consumeShareNonce : undefined
      });
      this.syncMeetingAndCallPlatformState();

      if (
        nextInMeeting !== prevInMeeting ||
        mState.connected !== prevConnected
      ) {
        const lcOut: Record<string, Object> = {};
        lcOut['inMeeting'] = nextInMeeting;
        lcOut['connected'] = mState.connected;
        lcOut['reconnecting'] = mState.reconnecting;
        lcOut['meetingId'] = mState.meetingId;
        this.automationHost.publishEvent(
          AUTOMATION_SUB_SESSION_LIFECYCLE,
          'SessionLifecycleChanged',
          JSON.stringify(lcOut)
        );
      }
      if (mState.micEnabled !== prevMic || mState.cameraEnabled !== prevCam) {
        const trkOut: Record<string, Object> = {};
        trkOut['micEnabled'] = mState.micEnabled;
        trkOut['cameraEnabled'] = mState.cameraEnabled;
        this.automationHost.publishEvent(
          AUTOMATION_SUB_TRACKS,
          'LocalTrackStateChanged',
          JSON.stringify(trkOut)
        );
      }
      if (mState.screenShareEnabled !== prevShare) {
        const shOut: Record<string, Object> = {};
        shOut['active'] = mState.screenShareEnabled;
        shOut['sharer'] = mState.activeShareParticipantId;
        this.automationHost.publishEvent(
          AUTOMATION_SUB_TRACKS,
          'ScreenShareChanged',
          JSON.stringify(shOut)
        );
      }
      if (mState.e2eeEnabled !== prevE2eeEnabled || mState.e2eeStatusText !== prevE2eeStatus) {
        const e2Out: Record<string, Object> = {};
        e2Out['enabled'] = mState.e2eeEnabled;
        e2Out['status'] = mState.e2eeStatusText;
        e2Out['recoveryNeeded'] = mState.e2eeRecoveryNeeded;
        this.automationHost.publishEvent(
          AUTOMATION_SUB_E2EE,
          'E2eeStateChanged',
          JSON.stringify(e2Out)
        );
      }
    });

    this.meetingEngine.setDisconnectNoticeListener((_reasonCode: string, message: string) => {
      if (this.snapshot.inMeeting || this.activeCallId.length > 0) {
        const endedCallId: string = this.activeCallId;
        this.activeCallId = '';
        this.networkBoost.deactivate();
        if (endedCallId.length > 0) {
          this.lastReportedCallActiveId = '';
          this.lastReportedCallAudioMicOn = null;
          this.lastReportedCallAudioSpeakerOn = null;
          PushRegistrationStore.reportCallState(
            endedCallId,
            voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
          ).catch(() => {});
        }
        this.pipAndSubWindow.cleanupAll().catch(() => {});
        this.shareFloatingController.hide().catch(() => {});
        this.continuousTask.stop().catch(() => {});
        this.patchSnapshot({
          inMeeting: false,
          pipActive: false,
          landscapeShareRequested: false,
          callSession: endedCallId.length > 0 ? null : this.snapshot.callSession,
          callRoomHandle: endedCallId.length > 0 ? 0 : this.snapshot.callRoomHandle,
          activeRoute: AppSecondaryRoute.NONE,
          activeTab: 'home',
          disconnectNoticeMessage: message
        });
        if (this.meetingEngine.getRoomHandle() > 0) {
          this.meetingEngine.leaveMeeting('disconnected').catch(() => {});
        }
        this.syncMeetingAndCallPlatformState();
      }
    });

    this.eventStream.addEventListener((evt: UserStreamEvent) => {
      this.handleUserStreamEvent(evt);
    });
    this.eventStream.addStateListener((connState: EventStreamConnectionState) => {
      if (connState === EventStreamConnectionState.CONNECTED) {
        const s: AuthSession | null = this.snapshot.session;
        if (s !== null && s.userId.length > 0) {
          this.pushStore.syncToServer(this.httpClient, s.userId, s.serverBaseUrl).catch(() => {});
        }
      } else if (
        connState === EventStreamConnectionState.DISCONNECTED ||
        connState === EventStreamConnectionState.RECONNECTING
      ) {
        this.flushPendingSinceSeq().catch(() => {});
      }
    });

    this.updateController.addListener((uState: AppUpdateUiState) => {
      this.patchSnapshot({ updateState: uState });
    });

    this.pipAndSubWindow.onPipMicToggle = () => {
      this.meetingEngine.toggleMicrophone(true);
    };
    this.pipAndSubWindow.onPipCameraSwitch = () => {
      this.meetingEngine.toggleCamera(true);
    };
    this.pipAndSubWindow.onPipHangup = () => {
      if (this.activeCallId.length > 0) {
        this.hangupCall();
      } else {
        this.leaveOrEndMeeting(false);
      }
    };
    this.pipAndSubWindow.onPipActiveChanged = (active: boolean) => {
      if (this.snapshot.pipActive !== active) {
        this.patchSnapshot({ pipActive: active });
      }
    };
    this.continuousTask.onToggleMute = () => {
      this.meetingEngine.toggleMicrophone(true);
    };
    this.continuousTask.onAnswer = () => {
      if (this.snapshot.incomingBanner !== null && this.snapshot.incomingBanner.callId.length > 0) {
        this.acceptIncomingCall(this.snapshot.incomingBanner.callId);
      }
    };
    this.continuousTask.onHangup = () => {
      if (this.activeCallId.length > 0) {
        this.hangupCall();
      } else if (this.snapshot.inMeeting) {
        this.leaveOrEndMeeting(false);
      }
    };
  }

  public addListener(listener: (snap: SessionUiSnapshot) => void): void {
    this.listeners.push(listener);
    listener(this.snapshot);
  }

  public removeListener(listener: (snap: SessionUiSnapshot) => void): void {
    const idx: number = this.listeners.indexOf(listener);
    if (idx >= 0) {
      this.listeners.splice(idx, 1);
    }
  }

  public getSnapshot(): SessionUiSnapshot {
    return this.snapshot;
  }

  public getMeetingEngine(): MeetingRoomEngine {
    return this.meetingEngine;
  }

  public getSubWindowController() {
    return this.pipAndSubWindow.getAnnotationController();
  }

  public getPipComponentController(): XComponentController {
    return this.pipAndSubWindow.getPipComponentController();
  }

  public registerSettingsBackHandler(fn: () => boolean): void {
    this.settingsBackHandler = fn;
  }

  public setSettingsInSubPage(inSub: boolean): void {
    this.patchSnapshot({ settingsInSubPage: inSub });
  }

  public selectTab(tabId: string): void {
    const safeTab: string = tabId === 'meeting' && !this.snapshot.inMeeting ? 'home' : tabId;
    const leavingOrEnteringSettings: boolean =
      this.snapshot.activeTab === 'settings' || safeTab === 'settings';
    if (leavingOrEnteringSettings) {
      this.callerBeforeAiSettings = null;
    }
    this.patchSnapshot({
      activeTab: safeTab,
      activeRoute: AppSecondaryRoute.NONE,
      settingsNavRequest: leavingOrEnteringSettings ? null : undefined,
      settingsInSubPage: leavingOrEnteringSettings ? false : undefined,
      settingsResetToRootNonce: leavingOrEnteringSettings
        ? this.snapshot.settingsResetToRootNonce + 1
        : undefined
    });
  }

  public consumeSettingsNavRequest(): void {
    if (this.snapshot.settingsNavRequest !== null) {
      this.patchSnapshot({ settingsNavRequest: null });
    }
  }

  public openSecondaryRoute(route: AppSecondaryRoute): void {
    this.patchSnapshot({ activeRoute: route });
  }

  public dismissSecondaryRoute(): void {
    this.patchSnapshot({ activeRoute: AppSecondaryRoute.NONE });
  }

  public toggleShareOrientation(): void {
    this.patchSnapshot({ landscapeShareRequested: !this.snapshot.landscapeShareRequested });
    this.syncMeetingAndCallPlatformState();
  }

  public setLandscapeLocked(locked: boolean): void {
    if (this.snapshot.landscapeShareRequested === locked) {
      return;
    }
    this.patchSnapshot({ landscapeShareRequested: locked });
    this.syncMeetingAndCallPlatformState();
  }

  public requestManualPip(): void {
    this.pipAndSubWindow.startManualPip().catch(() => {});
  }

  public dismissDisconnectNotice(): void {
    if (this.snapshot.disconnectNoticeMessage.length > 0) {
      this.patchSnapshot({ disconnectNoticeMessage: '' });
    }
  }

  public updatePrivacyShieldWindow(active: boolean): void {
    EntryRuntimeBridge.setPrivacyMode(active);
  }

  public updateShareOptions(next: ShareProtectionOptions): void {
    const copied: ShareProtectionOptions = copyShareProtectionOptions(next);
    this.patchSnapshot({ shareOptions: copied });
    this.saveShareOptions(copied);
    this.syncMeetingAndCallPlatformState();
  }

  public async bootstrap(): Promise<void> {
    if (this.bootstrapped) {
      return;
    }
    this.bootstrapped = true;

    try {
      if (this.hostPrefs.hasSync(KEY_LOCAL_E2EE_KEY)) {
        this.hostPrefs.deleteSync(KEY_LOCAL_E2EE_KEY);
        await this.hostPrefs.flush();
      }
      await this.settingsStore.loadServiceKeys();
    } catch (_) {
      this.patchSnapshot({ statusBannerText: AppStrings.get('storage_credential_save_failed') });
    }
    const settings: UserSettings = this.settingsStore.load();
    await this.preloadProfileSecrets(settings);
    this.patchSnapshot({ settings: settings });
    this.applySettingsSideEffects(settings);
    this.httpClient.configureEndpoint(settings.serverUrl, settings.allowHttpCleartext);
    this.syncSecretAndEngineSettings(settings);
    this.loadAiHistoryForCurrentAccount();

    try {
      const loginPrefs: LoginPrefs = this.credentialStore.getLoginPrefs();
      const bioAvailable: boolean = AuthBiometricHelper.isDeviceBiometricReady();
      const bioProtected: boolean = this.credentialStore.isBiometricProtected();
      const saved: AuthSession | null = bioProtected ? null : await this.credentialStore.loadActiveSession();
      const hasValidSaved: boolean = bioProtected
        ? await this.credentialStore.hasSavedSessionAvailable()
        : (saved !== null && !this.credentialStore.isSessionExpired(saved));
      const restoreDecision: number = BusinessNativeBridge.accountEvaluateSavedSession(
        loginPrefs.rememberAccount,
        hasValidSaved && !bioProtected,
        true,
        loginPrefs.autoLogin
      );
      const resolvedSavedAcc: string = loginPrefs.rememberAccount
        ? (saved !== null ? saved.userId : (loginPrefs.lastAccount.length > 0 ? loginPrefs.lastAccount : this.snapshot.savedAccount))
        : '';
      this.patchSnapshot({
        hasSavedToken: hasValidSaved,
        biometricAvailable: bioAvailable,
        biometricProtected: bioProtected && hasValidSaved,
        rememberAccount: loginPrefs.rememberAccount,
        autoLogin: loginPrefs.autoLogin,
        savedAccount: resolvedSavedAcc
      });
      if (!bioProtected && restoreDecision === 2 && hasValidSaved && saved !== null) {
        await this.completeAuthenticatedLogin(saved, false);
      }
    } catch (_err) {
    } finally {
      this.patchSnapshot({ initialized: true });
    }
  }

  private loadShareOptions(): ShareProtectionOptions {
    const def: ShareProtectionOptions = createDefaultShareProtectionOptions();
    return {
      captureSystemAudio: Boolean(this.hostPrefs.getSync(KEY_SHARE_AUDIO, def.captureSystemAudio)),
      privacyMode: Boolean(this.hostPrefs.getSync(KEY_SHARE_PRIVACY, def.privacyMode)),
      callProtection: Boolean(this.hostPrefs.getSync(KEY_SHARE_CALL_PROTECT, def.callProtection)),
      floatingBar: Boolean(this.hostPrefs.getSync(KEY_SHARE_FLOATING, def.floatingBar)),
      highClarity: Boolean(this.hostPrefs.getSync(KEY_SHARE_CLARITY, def.highClarity)),
      skipPromptNextTime: Boolean(this.hostPrefs.getSync(KEY_SHARE_SKIP, def.skipPromptNextTime))
    };
  }

  private saveShareOptions(opts: ShareProtectionOptions): void {
    try {
      this.hostPrefs.putSync(KEY_SHARE_AUDIO, opts.captureSystemAudio);
      this.hostPrefs.putSync(KEY_SHARE_PRIVACY, opts.privacyMode);
      this.hostPrefs.putSync(KEY_SHARE_CALL_PROTECT, opts.callProtection);
      this.hostPrefs.putSync(KEY_SHARE_FLOATING, opts.floatingBar);
      this.hostPrefs.putSync(KEY_SHARE_CLARITY, opts.highClarity);
      this.hostPrefs.putSync(KEY_SHARE_SKIP, opts.skipPromptNextTime);
      this.hostPrefs.flush();
    } catch (_err) {
    }
  }

  private patchSnapshot(patch: SessionUiPatch): void {
    const s: SessionUiSnapshot = this.snapshot;
    const next: SessionUiSnapshot = {
      initialized: patch.initialized !== undefined ? patch.initialized : s.initialized,
      session: patch.session !== undefined ? patch.session : s.session,
      profile: patch.profile !== undefined ? patch.profile : s.profile,
      savedAccount: patch.savedAccount !== undefined ? patch.savedAccount : s.savedAccount,
      hasSavedToken: patch.hasSavedToken !== undefined ? patch.hasSavedToken : s.hasSavedToken,
      biometricAvailable: patch.biometricAvailable !== undefined ? patch.biometricAvailable : s.biometricAvailable,
      biometricProtected: patch.biometricProtected !== undefined ? patch.biometricProtected : s.biometricProtected,
      rememberAccount: patch.rememberAccount !== undefined ? patch.rememberAccount : s.rememberAccount,
      autoLogin: patch.autoLogin !== undefined ? patch.autoLogin : s.autoLogin,
      regUrl: patch.regUrl !== undefined ? patch.regUrl : s.regUrl,
      authBusy: patch.authBusy !== undefined ? patch.authBusy : s.authBusy,
      authError: patch.authError !== undefined ? patch.authError : s.authError,
      authInfo: patch.authInfo !== undefined ? patch.authInfo : s.authInfo,
      settings: patch.settings !== undefined ? patch.settings : s.settings,
      activeTab: patch.activeTab !== undefined ? patch.activeTab : s.activeTab,
      activeRoute: patch.activeRoute !== undefined ? patch.activeRoute : s.activeRoute,
      settingsInSubPage: patch.settingsInSubPage !== undefined ? patch.settingsInSubPage : s.settingsInSubPage,
      settingsNavRequest: patch.settingsNavRequest !== undefined ? patch.settingsNavRequest : s.settingsNavRequest,
      settingsResetToRootNonce: patch.settingsResetToRootNonce !== undefined
        ? patch.settingsResetToRootNonce
        : s.settingsResetToRootNonce,
      catalog: patch.catalog !== undefined ? patch.catalog : s.catalog,
      directory: patch.directory !== undefined ? patch.directory : s.directory,
      presence: patch.presence !== undefined ? patch.presence : s.presence,
      contactSearchQuery: patch.contactSearchQuery !== undefined ? patch.contactSearchQuery : s.contactSearchQuery,
      contactsBusy: patch.contactsBusy !== undefined ? patch.contactsBusy : s.contactsBusy,
      inMeeting: patch.inMeeting !== undefined ? patch.inMeeting : s.inMeeting,
      pipActive: patch.pipActive !== undefined ? patch.pipActive : s.pipActive,
      meetingState: patch.meetingState !== undefined ? patch.meetingState : s.meetingState,
      shareOptions: patch.shareOptions !== undefined ? patch.shareOptions : s.shareOptions,
      landscapeShareRequested: patch.landscapeShareRequested !== undefined
        ? patch.landscapeShareRequested
        : s.landscapeShareRequested,
      incomingBanner: patch.incomingBanner !== undefined ? patch.incomingBanner : s.incomingBanner,
      callSession: patch.callSession !== undefined ? patch.callSession : s.callSession,
      callRoomHandle: patch.callRoomHandle !== undefined ? patch.callRoomHandle : s.callRoomHandle,
      callMicOn: patch.callMicOn !== undefined ? patch.callMicOn : s.callMicOn,
      callSpeakerOn: patch.callSpeakerOn !== undefined ? patch.callSpeakerOn : s.callSpeakerOn,
      callCamOn: patch.callCamOn !== undefined ? patch.callCamOn : s.callCamOn,
      updateState: patch.updateState !== undefined ? patch.updateState : s.updateState,
      statusBannerText: patch.statusBannerText !== undefined ? patch.statusBannerText : s.statusBannerText,
      disconnectNoticeMessage: patch.disconnectNoticeMessage !== undefined
        ? patch.disconnectNoticeMessage
        : s.disconnectNoticeMessage,
      appVersion: patch.appVersion !== undefined ? patch.appVersion : s.appVersion,
      copilotMessages: patch.copilotMessages !== undefined ? patch.copilotMessages : s.copilotMessages,
      copilotBusy: patch.copilotBusy !== undefined ? patch.copilotBusy : s.copilotBusy,
      copilotConversationState: patch.copilotConversationState !== undefined
        ? patch.copilotConversationState
        : s.copilotConversationState,
      copilotEndpointConfigured: patch.copilotEndpointConfigured !== undefined
        ? patch.copilotEndpointConfigured
        : s.copilotEndpointConfigured,
      copilotProfileSummary: patch.copilotProfileSummary !== undefined
        ? patch.copilotProfileSummary
        : s.copilotProfileSummary,
      copilotPendingImages: patch.copilotPendingImages !== undefined
        ? patch.copilotPendingImages
        : s.copilotPendingImages,
      voiceInputState: patch.voiceInputState !== undefined ? patch.voiceInputState : s.voiceInputState,
      hasChatSecret: patch.hasChatSecret !== undefined ? patch.hasChatSecret : s.hasChatSecret,
      hasSpeechSecret: patch.hasSpeechSecret !== undefined ? patch.hasSpeechSecret : s.hasSpeechSecret,
      savedChatKeyMismatch: patch.savedChatKeyMismatch !== undefined
        ? patch.savedChatKeyMismatch
        : s.savedChatKeyMismatch,
      chatProbeResult: patch.chatProbeResult !== undefined ? patch.chatProbeResult : s.chatProbeResult,
      speechProbeResult: patch.speechProbeResult !== undefined ? patch.speechProbeResult : s.speechProbeResult,
      minutesGenerating: patch.minutesGenerating !== undefined ? patch.minutesGenerating : s.minutesGenerating,
      minutesErrorText: patch.minutesErrorText !== undefined ? patch.minutesErrorText : s.minutesErrorText,
      minutesSourceLabel: patch.minutesSourceLabel !== undefined ? patch.minutesSourceLabel : s.minutesSourceLabel,
      catalogLoading: patch.catalogLoading !== undefined ? patch.catalogLoading : s.catalogLoading,
      actionBusy: patch.actionBusy !== undefined ? patch.actionBusy : s.actionBusy,
      reopenLobbyCopilotNonce: patch.reopenLobbyCopilotNonce !== undefined
        ? patch.reopenLobbyCopilotNonce
        : s.reopenLobbyCopilotNonce,
      reopenMeetingCopilotNonce: patch.reopenMeetingCopilotNonce !== undefined
        ? patch.reopenMeetingCopilotNonce
        : s.reopenMeetingCopilotNonce,
      shareAutoLaunchNonce: patch.shareAutoLaunchNonce !== undefined
        ? patch.shareAutoLaunchNonce
        : s.shareAutoLaunchNonce,
      savedMinutesList: patch.savedMinutesList !== undefined ? patch.savedMinutesList : s.savedMinutesList,
      openMinutesHistorySignal: patch.openMinutesHistorySignal !== undefined
        ? patch.openMinutesHistorySignal
        : s.openMinutesHistorySignal
    };
    this.snapshot = next;
    for (let i: number = 0; i < this.listeners.length; i++) {
      this.listeners[i](next);
    }
  }

  private applySettingsSideEffects(next: UserSettings): void {
    CohavoraTheme.setAppearanceMode(next.appearanceMode);
    let systemLang: string = '';
    try {
      systemLang = i18n.System.getSystemLanguage();
    } catch (_err) {
      systemLang = '';
    }
    AppStrings.setLanguagePreference(next.appLanguage, systemLang);
    AppStorage.setOrCreate(APP_LANGUAGE_STORAGE_KEY, AppStrings.currentLanguageCode());
    try {
      if (next.appLanguage === AppLanguage.ZH_CN) {
        i18n.System.setAppPreferredLanguage('zh-Hans');
      } else if (next.appLanguage === AppLanguage.EN_US) {
        i18n.System.setAppPreferredLanguage('en-Latn-US');
      } else {
        i18n.System.setAppPreferredLanguage('default');
      }
    } catch (_langErr) {
    }
    const palette = CohavoraTheme.currentPalette();
    EntryRuntimeBridge.updateSystemBarAppearance(this.snapshot.inMeeting || palette.isDark);
    this.httpClient.setTrustUserCa(next.trustUserCa);
    try {
      KernelNativeBridge.setTrustUserCa(next.trustUserCa);
    } catch (_caErr) {}
    try {
      if (next.videoEncoderMode === VideoEncoderMode.HARDWARE_FIRST) {
        KernelInfoProvider.setVideoEncoderPreference(KernelVideoEncoderPreference.HARDWARE_FIRST);
      } else if (next.videoEncoderMode === VideoEncoderMode.SOFTWARE_ONLY) {
        KernelInfoProvider.setVideoEncoderPreference(KernelVideoEncoderPreference.SOFTWARE_ONLY);
      } else {
        KernelInfoProvider.setVideoEncoderPreference(KernelVideoEncoderPreference.AUTO);
      }
    } catch (_encErr) {}
  }

  // --- EntryHostListener ---

  public onForegroundChanged(foreground: boolean): void {
    this.appInForeground = foreground;
    const s: SessionUiSnapshot = this.snapshot;
    if (foreground) {
      if (s.pipActive) {
        this.patchSnapshot({ pipActive: false });
      }
      if (s.session !== null && s.session.imToken.length > 0) {
        this.httpClient.evictIdleConnections();
        this.eventStream.reconnectNow(true);
        this.checkActiveIncomingCall();
        this.pushStore.syncToServer(this.httpClient, s.session.userId, s.session.serverBaseUrl).then((synced: boolean) => {
          if (!synced) {
            return this.pushStore.refreshTokenAndRegister(this.httpClient, s.session!.userId, s.session!.serverBaseUrl);
          }
          return '';
        }).catch(() => {});
      }
    } else {
      this.voiceInputController.onAppBackgrounded();
      this.flushPendingSinceSeq().catch(() => {});
      const shouldAutoPip: boolean = PipPolicy.shouldEnterPipOnBackground(
        s.inMeeting,
        s.meetingState.connected,
        s.meetingState.screenShareEnabled
      );
      if (shouldAutoPip && !s.pipActive) {
        this.patchSnapshot({ pipActive: true });
      }
    }
    this.syncMeetingAndCallPlatformState();
  }

  public onSystemLanguageChanged(langHint: string): void {
    AppStrings.setLanguagePreference(this.snapshot.settings.appLanguage, langHint);
    AppStorage.setOrCreate(APP_LANGUAGE_STORAGE_KEY, AppStrings.currentLanguageCode());
  }

  public onWindowStageAvailable(_stage: window.WindowStage | null): void {
    this.syncMeetingAndCallPlatformState();
  }

  public onPushTokenUpdated(token: string): void {
    const sess: AuthSession | null = this.snapshot.session;
    const uid: string = sess !== null ? sess.userId : '';
    const baseUrl: string = sess !== null ? sess.serverBaseUrl : '';
    this.pushStore.handleUpdatedToken(token, this.httpClient, uid, baseUrl).catch(() => {});
  }

  public onWantCommand(cmd: EntryAbilityWantCommand): void {
    if (cmd.debugPushWakeJson !== undefined && cmd.debugPushWakeJson.length > 0) {
      const dbgSignal: PushWakeSignal | null = PushRegistrationStore.parseWakeSignal(cmd.debugPushWakeJson);
      if (dbgSignal !== null) {
        this.handlePushWakeSignal(dbgSignal).catch(() => {});
      }
    }
    if (cmd.voipPushSignalJson !== undefined && cmd.voipPushSignalJson.length > 0) {
      const pushSignal: PushWakeSignal | null = PushRegistrationStore.parseWakeSignal(cmd.voipPushSignalJson);
      if (pushSignal !== null) {
        this.handlePushWakeSignal(pushSignal).catch(() => {});
      }
    }
    if (cmd.voipPushCallId.length > 0) {
      const voipInvite: CallInviteMessage = {
        callId: cmd.voipPushCallId,
        roomName: '',
        livekitUrl: '',
        livekitToken: '',
        e2eeRequired: false,
        callerUserId: cmd.voipPushCallerName.length > 0 ? cmd.voipPushCallerName : 'caller',
        callerNickname: cmd.voipPushCallerName.length > 0 ? cmd.voipPushCallerName : 'Incoming Call',
        callerFaceUrl: '',
        calleeUserId: this.snapshot.session !== null ? this.snapshot.session.userId : '',
        calleeNickname: '',
        callType: cmd.voipPushCallType === 'audio' ? CallType.AUDIO : CallType.VIDEO,
        createdAtMs: Date.now(),
        timeoutSeconds: 45,
        endReason: ''
      };
      this.presentIncomingCallInvite(voipInvite);
      this.httpClient.evictIdleConnections();
      if (this.snapshot.session !== null && this.snapshot.session.imToken.length > 0) {
        this.eventStream.reconnectNow(true);
      }
      this.checkActiveIncomingCall().catch(() => {});
    }
    if (cmd.automationPort > 0 && cmd.automationSecret.length > 0) {
      this.startAutomationWs(cmd.automationPort, cmd.automationSecret, cmd.automationReadyFile);
    }
    if (cmd.autoLoginAccount.length > 0 && cmd.autoLoginPassword.length > 0 && this.snapshot.session === null) {
      this.login(
        cmd.autoLoginAccount,
        cmd.autoLoginPassword,
        this.snapshot.settings.serverUrl,
        this.snapshot.regUrl,
        this.snapshot.settings.allowHttpCleartext
      );
    }
    if (cmd.callAction === 'accept' && cmd.callId.length > 0) {
      this.acceptIncomingCall(cmd.callId);
    } else if (cmd.callAction === 'decline' && cmd.callId.length > 0) {
      this.declineIncomingCall(cmd.callId);
    } else if (cmd.debugIncomingCallId.length > 0) {
      const debugInvite: CallInviteMessage = {
        callId: cmd.debugIncomingCallId,
        roomName: '',
        livekitUrl: '',
        livekitToken: '',
        e2eeRequired: false,
        callerUserId: cmd.debugCallerName.length > 0 ? cmd.debugCallerName : 'debug_caller',
        callerNickname: cmd.debugCallerName.length > 0 ? cmd.debugCallerName : 'Debug Caller',
        callerFaceUrl: '',
        calleeUserId: this.snapshot.session !== null ? this.snapshot.session.userId : '',
        calleeNickname: '',
        callType: cmd.debugCallType === 'audio' ? CallType.AUDIO : CallType.VIDEO,
        createdAtMs: Date.now(),
        timeoutSeconds: 45,
        endReason: ''
      };
      this.presentIncomingCallInvite(debugInvite);
    } else if (cmd.shareAction === 'stop') {
      this.meetingEngine.stopScreenShare().catch(() => {});
    } else if (cmd.shareAction === 'toggle_audio') {
      const nextOpts: ShareProtectionOptions = copyShareProtectionOptions(this.snapshot.shareOptions);
      nextOpts.captureSystemAudio = !nextOpts.captureSystemAudio;
      this.updateShareOptions(nextOpts);
      this.meetingEngine.setShareSystemAudioEnabled(nextOpts.captureSystemAudio);
    } else if (cmd.shareAction === 'return') {
      if (this.snapshot.inMeeting) {
        this.patchSnapshot({ activeTab: 'meeting', activeRoute: AppSecondaryRoute.NONE });
      }
    } else if (cmd.meetingId.length > 0 && this.snapshot.session !== null) {
      this.joinMeeting(
        cmd.meetingId,
        '',
        this.snapshot.settings.defaultMicOn,
        this.snapshot.settings.defaultCameraOn,
        this.snapshot.settings.e2eeEnabled,
        ''
      );
    }
  }

  public onBackPressed(): boolean {
    if (this.snapshot.disconnectNoticeMessage.length > 0) {
      this.dismissDisconnectNotice();
      return true;
    }
    if (this.snapshot.inMeeting && this.snapshot.landscapeShareRequested) {
      this.setLandscapeLocked(false);
      return true;
    }
    if (this.snapshot.activeRoute !== AppSecondaryRoute.NONE) {
      this.dismissSecondaryRoute();
      return true;
    }
    if (this.snapshot.activeTab === 'settings' && this.settingsBackHandler !== null) {
      if (this.settingsBackHandler()) {
        return true;
      }
    }
    if (this.snapshot.inMeeting && this.snapshot.activeTab === 'meeting') {
      this.patchSnapshot({ activeTab: 'home' });
      return true;
    }
    return false;
  }

  // --- Auth & Session ---

  public getLoginCallbacks(): LoginCallbacks {
    return {
      onLogin: (account: string, password: string, serverUrl: string, regUrl: string, allowHttp: boolean) => {
        this.login(account, password, serverUrl, regUrl, allowHttp);
      },
      onRegister: (
        account: string,
        nickname: string,
        password: string,
        serverUrl: string,
        regUrl: string,
        allowHttp: boolean
      ) => {
        this.registerAccount(account, nickname, password, serverUrl, regUrl, allowHttp);
      },
      onGuestLogin: (nickname: string, serverUrl: string, allowHttp: boolean) => {
        this.guestLogin(nickname, serverUrl, allowHttp);
      },
      onResumeSession: () => {
        if (this.credentialStore.isBiometricProtected()) {
          this.biometricResumeSavedSession();
        } else {
          this.resumeSavedSession();
        }
      },
      onBiometricLogin: () => {
        this.biometricResumeSavedSession();
      },
      onLoginPrefsChange: (rememberAccount: boolean, autoLogin: boolean) => {
        this.patchSnapshot({
          rememberAccount: rememberAccount,
          autoLogin: autoLogin
        });
        this.credentialStore.saveLoginPrefs({
          rememberAccount: rememberAccount,
          autoLogin: autoLogin,
          lastAccount: rememberAccount ? this.snapshot.savedAccount : ''
        }).catch(() => {});
      }
    };
  }

  public async login(
    account: string,
    password: string,
    serverUrl: string,
    regUrl: string,
    allowHttp: boolean
  ): Promise<boolean> {
    const trimmedAccount: string = account.trim();
    const evalRes: ServiceEndpointEvaluation = ServiceEndpointPolicy.evaluate(serverUrl, allowHttp);
    if (!evalRes.isRequestAllowed()) {
      this.patchSnapshot({ authError: evalRes.getReason() });
      return false;
    }
    const canonicalServer: string = evalRes.canonicalUrl;
    const cleanReg: string = regUrl.trim().length > 0 ? regUrl.trim() : canonicalServer;

    const updatedSettings: UserSettings = copyUserSettings(this.snapshot.settings);
    updatedSettings.serverUrl = canonicalServer;
    updatedSettings.allowHttpCleartext = allowHttp;
    await this.settingsStore.save(updatedSettings);
    this.httpClient.configureEndpoint(canonicalServer, allowHttp);
    try {
      const accToSave: string = this.snapshot.rememberAccount ? trimmedAccount : '';
      this.hostPrefs.putSync(KEY_SAVED_ACCOUNT, accToSave);
      this.hostPrefs.putSync(KEY_SAVED_REG_URL, cleanReg);
      this.hostPrefs.flush();
      await this.credentialStore.saveLoginPrefs({
        rememberAccount: this.snapshot.rememberAccount,
        autoLogin: this.snapshot.autoLogin,
        lastAccount: accToSave
      });
    } catch (_err) {
    }

    this.patchSnapshot({
      settings: updatedSettings,
      savedAccount: this.snapshot.rememberAccount ? trimmedAccount : '',
      regUrl: cleanReg,
      authBusy: true,
      authError: '',
      authInfo: ''
    });

    const body: Record<string, Object> = {};
    body['account'] = trimmedAccount;
    body['password'] = password;
    const res = await this.httpClient.postJson<AuthSession>(
      OpenMeetingEndpoints.LOGIN,
      body,
      (rec: Record<string, Object>) => OpenMeetingJsonParsers.parseAuthSession(rec, canonicalServer, allowHttp),
      canonicalServer
    );
    if (!res.ok || res.data === null) {
      this.patchSnapshot({
        authBusy: false,
        authError: res.errMsg.length > 0 ? res.errMsg : AppStrings.get('error_network_unavailable')
      });
      return false;
    }
    await this.completeAuthenticatedLogin(res.data, true);
    return true;
  }

  public async registerAccount(
    account: string,
    nickname: string,
    password: string,
    serverUrl: string,
    regUrl: string,
    allowHttp: boolean
  ): Promise<boolean> {
    const evalRes: ServiceEndpointEvaluation = ServiceEndpointPolicy.evaluate(
      regUrl.trim().length > 0 ? regUrl.trim() : serverUrl,
      allowHttp
    );
    if (!evalRes.isRequestAllowed()) {
      this.patchSnapshot({ authError: evalRes.getReason() });
      return false;
    }
    this.patchSnapshot({ authBusy: true, authError: '', authInfo: '' });
    const body: Record<string, Object> = {};
    body['account'] = account.trim();
    body['nickname'] = nickname.trim().length > 0 ? nickname.trim() : account.trim();
    body['password'] = password;

    const regRes = await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.REGISTER,
      body,
      (_rec: Record<string, Object>) => true,
      evalRes.canonicalUrl
    );
    if (!regRes.ok) {
      this.patchSnapshot({ authBusy: false, authError: regRes.errMsg });
      return false;
    }
    return this.login(account, password, serverUrl, regUrl, allowHttp);
  }

  public async guestLogin(_nickname: string, _serverUrl: string, _allowHttp: boolean): Promise<void> {
    this.patchSnapshot({
      authBusy: false,
      authError: EntryStrings.guestAuthRequired()
    });
  }

  public async resumeSavedSession(): Promise<void> {
    if (this.credentialStore.isBiometricProtected()) {
      await this.biometricResumeSavedSession();
      return;
    }
    const saved: AuthSession | null = await this.credentialStore.loadActiveSession();
    if (saved === null || this.credentialStore.isSessionExpired(saved)) {
      this.patchSnapshot({
        hasSavedToken: false,
        biometricProtected: false,
        authError: AppStrings.get('auth_token_expired')
      });
      return;
    }
    this.patchSnapshot({ authBusy: true, authError: '' });
    await this.completeAuthenticatedLogin(saved, false);
  }

  public async biometricResumeSavedSession(): Promise<void> {
    this.patchSnapshot({ authBusy: true, authError: '' });
    let lastBioErr: string = '';
    let lastCanceled: boolean = false;
    const isProtected: boolean = this.credentialStore.isBiometricProtected();
    try {
      const saved: AuthSession | null = await this.credentialStore.loadActiveSessionWithBiometric(
        async (challenge: Uint8Array): Promise<Uint8Array | null> => {
          const authRes: BiometricTokenResult = await AuthBiometricHelper.authenticateWithChallenge(
            challenge,
            EntryStrings.biometricPromptTitle(),
            AppStrings.currentLanguageCode()
          );
          if (authRes.status === 'canceled') {
            lastCanceled = true;
            return null;
          }
          if (authRes.status !== 'success') {
            lastBioErr = authRes.errorMessage;
            return null;
          }
          if (authRes.token !== null && authRes.token.byteLength > 0) {
            return authRes.token;
          }
          return isProtected ? null : new Uint8Array([1]);
        }
      );
      if (lastCanceled) {
        this.patchSnapshot({ authBusy: false });
        return;
      }
      if (lastBioErr.length > 0) {
        this.patchSnapshot({ authBusy: false, authError: lastBioErr });
        return;
      }
      if (saved === null || this.credentialStore.isSessionExpired(saved)) {
        this.patchSnapshot({
          authBusy: false,
          hasSavedToken: false,
          biometricProtected: false,
          authError: AppStrings.get('auth_token_expired')
        });
        return;
      }
      const upgradeBio: boolean = !isProtected && AuthBiometricHelper.isDeviceBiometricReady();
      await this.completeAuthenticatedLogin(saved, upgradeBio);
    } catch (_err) {
      this.patchSnapshot({
        authBusy: false,
        authError: lastBioErr.length > 0 ? lastBioErr : AppStrings.get('auth_token_expired')
      });
    }
  }

  private async completeAuthenticatedLogin(session: AuthSession, persistToken: boolean): Promise<void> {
    this.authRevision += 1;
    const rev: number = this.authRevision;

    this.httpClient.configureEndpoint(session.serverBaseUrl, session.allowHttpCleartext);
    this.httpClient.setTrustUserCa(this.snapshot.settings.trustUserCa);
    this.httpClient.setSession(session);
    if (persistToken && session.imToken.length > 0) {
      await this.credentialStore.saveSession(session);
    }

    this.callCoordinator = new CallInviteCoordinatorBridge(session.userId);
    this.catalogCoordinator = new MeetingCatalogCoordinatorBridge();
    this.presenceCoordinator = new PresenceWatchCoordinatorBridge();

    const cachedEntry: ScopedContactsCacheEntry | null = await this.loadCachedContacts(session);
    if (cachedEntry !== null) {
      this.applyContactsAndTree(cachedEntry.directory, cachedEntry.orgTree);
    }

    const scope: AccountScope = AccountScope.create(session.serverBaseUrl, session.userId);
    this.cachedAccountScope = scope;
    const sinceSeq: number = await this.contactsCache.loadSinceSeq(scope);
    this.pendingSinceSeq = sinceSeq;
    this.lastFlushedSinceSeq = sinceSeq;

    this.patchSnapshot({
      session: session,
      hasSavedToken: session.imToken.length > 0,
      biometricProtected: this.credentialStore.isBiometricProtected(),
      authBusy: false,
      authError: '',
      authInfo: '',
      activeTab: 'home'
    });
    this.bindCallDeclineReceiver();
    this.voiceInputController.cancel().catch(() => {});
    this.assistantSession.setE2eeAuthorized(false);
    this.aiSecretStore.clearAllMemoryCache();
    this.patchSnapshot({
      copilotPendingImages: [],
      minutesErrorText: ''
    });
    await this.preloadProfileSecrets(this.snapshot.settings);
    this.loadAiHistoryForCurrentAccount();
    this.syncSecretAndEngineSettings(this.snapshot.settings);

    if (this.appInForeground && !this.notificationPromptAttempted) {
      this.notificationPromptAttempted = true;
      notificationManager.requestEnableNotification(this.context).catch(() => {});
    }

    const authEvt: Record<string, Object> = {};
    authEvt['loggedIn'] = true;
    authEvt['userId'] = session.userId;
    this.automationHost.publishEvent(AUTOMATION_SUB_AUTH, 'AuthStateChanged', JSON.stringify(authEvt));

    if (session.imToken.length > 0) {
      this.eventStream.start(
        session.serverBaseUrl,
        session.imToken,
        sinceSeq,
        this.httpClient.currentAuthRevision()
      );
      await this.refreshProfileAndCatalog(rev);
      await this.refreshContactsAndOrg(rev);
      await this.checkActiveIncomingCall();
      this.pushStore.syncToServer(this.httpClient, session.userId, session.serverBaseUrl).then((synced: boolean) => {
        if (!synced) {
          return this.pushStore.refreshTokenAndRegister(this.httpClient, session.userId, session.serverBaseUrl);
        }
        return '';
      }).catch(() => {});
    }
  }

  private async loadCachedContacts(session: AuthSession): Promise<ScopedContactsCacheEntry | null> {
    try {
      const scope: AccountScope = AccountScope.create(session.serverBaseUrl, session.userId);
      return await this.contactsCache.loadSnapshot(scope);
    } catch (_err) {
      return null;
    }
  }

  private async handleSessionRevoked(reason: string): Promise<void> {
    await this.performLogout(reason.length > 0 ? reason : AppStrings.get('auth_token_expired'));
  }

  public async performLogout(infoBanner: string = ''): Promise<void> {
    this.authRevision += 1;
    this.flushAiHistoryNow();
    this.clearSessionTimers();
    this.pendingSinceSeq = 0;
    this.lastFlushedSinceSeq = 0;
    this.cachedAccountScope = null;
    this.inFlightContactsRefresh = null;
    this.inFlightContactsRev = -1;
    this.pendingWirelessShareNonce = 0;
    this.lastShareElapsedMs = 0;
    this.callerBeforeAiSettings = null;
    this.callNotification.unregisterDeclineReceiver();
    const oldSession: AuthSession | null = this.snapshot.session;
    this.networkBoost.deactivate();
    this.eventStream.stop();
    await this.meetingEngine.leaveMeeting('logout');
    await this.hangupCall();
    await this.continuousTask.stop();
    await this.pipAndSubWindow.cleanupAll();
    await this.shareFloatingController.hide();

    if (oldSession !== null) {
      this.pushStore.unregisterDetached(
        this.httpClient,
        oldSession.serverBaseUrl,
        oldSession.imToken,
        oldSession.userId
      );
    }

    if (oldSession !== null && oldSession.imToken.length > 0) {
      const body: Record<string, Object> = {};
      body['userID'] = oldSession.userId;
      this.httpClient.postJson<boolean>(
        OpenMeetingEndpoints.LOGOUT,
        body,
        (_r: Record<string, Object>) => true,
        oldSession.serverBaseUrl
      );
      await this.credentialStore.clearSession(oldSession.serverBaseUrl, oldSession.userId);
      try {
        await this.contactsCache.clearScope(AccountScope.create(oldSession.serverBaseUrl, oldSession.userId));
      } catch (_clearErr) {
      }
    }
    this.httpClient.setSession(null);

    if (this.callCoordinator !== null) {
      this.callCoordinator.close();
      this.callCoordinator = null;
    }
    if (this.catalogCoordinator !== null) {
      this.catalogCoordinator.close();
      this.catalogCoordinator = null;
    }
    if (this.presenceCoordinator !== null) {
      this.presenceCoordinator.close();
      this.presenceCoordinator = null;
    }

    this.scheduleDataSource.updateItems([], (s: ScheduledMeetingItem) => s.meetingId, (a, b) => a.meetingId === b.meetingId);
    this.historyDataSource.updateItems([], (h: MeetingRecordItem) => h.recordId, (a, b) => a.recordId === b.recordId);
    const logoutEvt: Record<string, Object> = {};
    logoutEvt['loggedIn'] = false;
    logoutEvt['userId'] = '';
    logoutEvt['reason'] = infoBanner;
    this.automationHost.publishEvent(AUTOMATION_SUB_AUTH, 'AuthStateChanged', JSON.stringify(logoutEvt));
    this.contactsDataSource.updateItems([], (c: ContactUser) => c.userId, (a, b) => a.userId === b.userId);
    this.friendRequestsDataSource.updateItems([], (r: FriendRequestItem) => r.requestId, (a, b) => a.requestId === b.requestId);
    this.starredDataSource.updateItems([], (c: ContactUser) => c.userId, (a, b) => a.userId === b.userId);
    this.orgTreeModel.setTree(createEmptyOrgTree(), false);

    this.voiceInputController.cancel().catch(() => {});
    this.cancelAiMeetingMinutes();
    this.clearMemoryOnlyProfileSecrets();
    this.aiSecretStore.clearAllMemoryCache();
    this.assistantSession.setE2eeAuthorized(false);

    this.patchSnapshot({
      session: null,
      profile: null,
      hasSavedToken: false,
      biometricProtected: false,
      authBusy: false,
      actionBusy: false,
      catalogLoading: false,
      authInfo: infoBanner,
      catalog: createEmptyMeetingCatalog(),
      directory: createEmptyContactDirectory(),
      presence: new ContactPresenceSnapshot(),
      inMeeting: false,
      pipActive: false,
      meetingState: createInitialMeetingUiState(),
      incomingBanner: null,
      callSession: null,
      shareAutoLaunchNonce: 0,
      copilotPendingImages: [],
      minutesGenerating: false,
      minutesErrorText: '',
      minutesSourceLabel: '',
      chatProbeResult: createIdleCopilotProbeResult(),
      speechProbeResult: createIdleCopilotProbeResult(),
      activeRoute: AppSecondaryRoute.NONE,
      activeTab: 'home',
      settingsNavRequest: null,
      settingsInSubPage: false
    });
    this.loadAiHistoryForCurrentAccount();
    this.syncSecretAndEngineSettings(this.snapshot.settings);
    this.syncMeetingAndCallPlatformState();
  }

  // --- Home / Meetings ---

  public getHomeCallbacks(): HomeCallbacks {
    return {
      onQuickMeeting: () => {
        this.createImmediateMeeting();
      },
      onJoinMeeting: (
        code: string,
        password: string,
        micOn: boolean,
        camOn: boolean,
        e2eeEnabled: boolean,
        e2eeKey: string
      ) => {
        this.joinMeeting(code, password, micOn, camOn, e2eeEnabled, e2eeKey);
      },
      onScheduleMeeting: (
        title: string,
        startTimeMs: number,
        durationMin: number,
        password: string,
        e2eeEnabled: boolean,
        repeatType?: string,
        inviteeUserIds?: Array<string>
      ) => {
        this.bookMeeting(
          title,
          startTimeMs,
          durationMin,
          password,
          e2eeEnabled,
          repeatType !== undefined ? repeatType : 'None',
          inviteeUserIds !== undefined ? inviteeUserIds : []
        );
      },
      onUpdateScheduledMeeting: (
        meetingId: string,
        title: string,
        startTimeMs: number,
        durationMin: number,
        password: string,
        repeatType: string,
        inviteeUserIds: Array<string>
      ) => {
        this.updateScheduledMeeting(
          meetingId,
          title,
          startTimeMs,
          durationMin,
          password,
          repeatType,
          inviteeUserIds
        );
      },
      onFetchMeetingDetail: async (meetingId: string): Promise<ScheduledMeetingItem | null> => {
        return this.fetchMeetingDetail(meetingId);
      },
      onUpdateProfile: async (
        nickname: string,
        email: string,
        phone: string,
        signature: string
      ): Promise<boolean> => {
        return this.updateUserProfile(nickname, email, phone, signature);
      },
      onCancelMeeting: (meetingId: string) => {
        this.cancelScheduledMeeting(meetingId);
      },
      onEnterScheduledMeeting: (item: ScheduledMeetingItem, password?: string) => {
        this.joinMeeting(
          item.meetingNumber.length > 0 ? item.meetingNumber : item.meetingId,
          password !== undefined ? password : '',
          this.snapshot.settings.defaultMicOn,
          this.snapshot.settings.defaultCameraOn,
          this.snapshot.settings.e2eeEnabled,
          ''
        );
      },
      onMatchesActiveMeeting: (item: ScheduledMeetingItem): boolean => {
        if (!this.snapshot.inMeeting) {
          return false;
        }
        return BusinessNativeBridge.catalogMatchesActiveMeeting(
          this.snapshot.meetingState.meetingId,
          this.snapshot.meetingState.meetingNumber,
          item.meetingId,
          item.meetingNumber,
          item.meetingId,
          item.meetingNumber
        );
      },
      onRefreshCatalog: () => {
        this.refreshProfileAndCatalog(this.authRevision);
      },
      onOpenWirelessShare: () => {
        this.openSecondaryRoute(AppSecondaryRoute.SHARE_CONSOLE);
      },
      onOpenAiMinutes: () => {
        this.patchSnapshot({
          activeTab: 'settings',
          activeRoute: AppSecondaryRoute.NONE,
          settingsNavRequest: new SettingsNavRequest(SettingsPage.AiAssistant, Date.now(), 0)
        });
      },
      onReturnActiveMeeting: () => {
        this.patchSnapshot({
          activeTab: 'meeting',
          activeRoute: AppSecondaryRoute.NONE
        });
      },
      onAskCopilot: (prompt: string) => {
        this.askCopilot(prompt);
      },
      onCancelCopilot: () => {
        this.cancelCopilot();
      },
      onConfirmCopilotAction: (actionId: string) => {
        this.confirmCopilotAction(actionId);
      },
      onRejectCopilotAction: (actionId: string) => {
        this.rejectCopilotAction(actionId);
      },
      onClearCopilot: () => {
        this.clearCopilot();
      },
      onExportMinutesMarkdown: (item: SavedMeetingMinutesItem) => {
        this.exportSavedMinutesMarkdown(item);
      },
      onDeleteSavedMinutes: (id: string) => {
        this.deleteSavedMinutes(id);
      }
    };
  }

  private async refreshProfileAndCatalog(rev: number): Promise<void> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null || session.imToken.length === 0) {
      return;
    }
    this.patchSnapshot({ catalogLoading: true });
    try {
      const profBody: Record<string, Object> = {};
      profBody['targetUserID'] = session.userId;
      const profRes = await this.httpClient.postJson<UserProfile>(
        OpenMeetingEndpoints.USER_GET_PROFILE,
        profBody,
        OpenMeetingJsonParsers.parseUserProfile
      );
      if (rev !== this.authRevision) {
        return;
      }
      if (profRes.ok && profRes.data !== null) {
        this.patchSnapshot({ profile: profRes.data });
      }

      const meetBody: Record<string, Object> = {};
      meetBody['userID'] = session.userId;
      meetBody['status'] = ['In-Progress', 'Scheduled', 'Ended'];
      const catRes = await this.httpClient.postJson<MeetingScheduleCatalog>(
        OpenMeetingEndpoints.GET_MEETINGS,
        meetBody,
        OpenMeetingJsonParsers.parseMeetingCatalog
      );
      if (rev !== this.authRevision || !catRes.ok || catRes.data === null) {
        return;
      }
      this.applyMeetingCatalog(catRes.data);
    } finally {
      if (rev === this.authRevision) {
        this.patchSnapshot({ catalogLoading: false });
      }
    }
  }

  private applyMeetingCatalog(cat: MeetingScheduleCatalog): void {
    if (this.catalogCoordinator !== null) {
      try {
        const catPayload: Record<string, Object> = {};
        catPayload['meetings'] = cat.upcomingMeetings;
        this.catalogCoordinator.applyJson(JSON.stringify(catPayload));
      } catch (_catErr) {}
    }
    this.patchSnapshot({ catalog: cat });
    this.scheduleDataSource.updateItems(
      cat.upcomingMeetings,
      (m: ScheduledMeetingItem) => m.meetingId,
      (a: ScheduledMeetingItem, b: ScheduledMeetingItem) =>
        a.meetingId === b.meetingId && a.title === b.title && a.status === b.status && a.startTimeMs === b.startTimeMs
    );
    this.historyDataSource.updateItems(
      cat.meetingRecords,
      (r: MeetingRecordItem) => r.recordId,
      (a: MeetingRecordItem, b: MeetingRecordItem) =>
        a.recordId === b.recordId && a.title === b.title && a.summaryText === b.summaryText
    );
  }

  public async createImmediateMeeting(key: string = ''): Promise<boolean> {
    return this.createImmediateMeetingWithOptions(
      this.snapshot.settings.defaultMicOn,
      this.snapshot.settings.defaultCameraOn,
      this.snapshot.settings.e2eeEnabled,
      key
    );
  }

  public async startWirelessShareQuickMeeting(
    micOn: boolean,
    e2eeEnabled: boolean,
    e2eeKey: string = ''
  ): Promise<boolean> {
    if (this.snapshot.inMeeting) {
      const nonce: number = Date.now();
      this.patchSnapshot({
        activeRoute: AppSecondaryRoute.SHARE_CONSOLE,
        shareAutoLaunchNonce: nonce
      });
      return true;
    }
    this.pendingWirelessShareNonce = Date.now();
    const entered: boolean = await this.createImmediateMeetingWithOptions(
      micOn,
      false,
      e2eeEnabled,
      e2eeKey
    );
    if (!entered) {
      this.pendingWirelessShareNonce = 0;
    }
    return entered;
  }

  public async joinMeetingAndWirelessShare(
    code: string,
    password: string,
    micOn: boolean,
    e2eeEnabled: boolean,
    e2eeKey: string = ''
  ): Promise<boolean> {
    this.pendingWirelessShareNonce = Date.now();
    const entered: boolean = await this.joinMeeting(
      code,
      password,
      micOn,
      false,
      e2eeEnabled,
      e2eeKey
    );
    if (!entered) {
      this.pendingWirelessShareNonce = 0;
    }
    return entered;
  }

  private async createImmediateMeetingWithOptions(
    micOn: boolean,
    camOn: boolean,
    e2eeRequired: boolean,
    key: string = '',
    customTitle: string = '',
    durationMin: number = 60
  ): Promise<boolean> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null) {
      return false;
    }
    let resolvedKey: string = key.trim();
    if (e2eeRequired && resolvedKey.length === 0 && this.snapshot.settings.presetE2eeKey.trim().length > 0) {
      resolvedKey = this.snapshot.settings.presetE2eeKey.trim();
    }
    if (e2eeRequired && resolvedKey.length === 0) {
      resolvedKey = await this.askForRoomKey(EntryStrings.startQuickMeeting());
      if (resolvedKey.length === 0 || this.snapshot.session !== session) {
        return false;
      }
    }
    this.patchSnapshot({ actionBusy: true });
    try {
      const nowSec: number = Math.floor(Date.now() / 1000);
      const info: Record<string, Object> = {};
      info['title'] = customTitle.trim().length > 0
        ? customTitle.trim()
        : `${session.nickname.length > 0 ? session.nickname : session.userId} - Cohavora`;
      info['scheduledTime'] = nowSec;
      info['meetingDuration'] = Math.max(15, Math.min(1440, durationMin)) * 60;
      info['password'] = '';

      const setting: Record<string, Object> = {};
      setting['canParticipantsEnableCamera'] = true;
      setting['canParticipantsShareScreen'] = true;
      setting['canParticipantsUnmuteMicrophone'] = true;
      setting['disableCameraOnJoin'] = !camOn;
      setting['disableMicrophoneOnJoin'] = !micOn;

      const body: Record<string, Object> = {};
      body['creatorUserID'] = session.userId;
      body['creatorDefinedMeetingInfo'] = info;
      body['setting'] = setting;

      const res = await this.httpClient.postJson<LiveKitJoinCredentials>(
        OpenMeetingEndpoints.CREATE_IMMEDIATE_MEETING,
        body,
        (rec: Record<string, Object>) => OpenMeetingJsonParsers.parseLiveKitCredentials(rec), '', e2eeRequired
      );
      if (!res.ok || res.data === null) {
        this.patchSnapshot({ statusBannerText: res.errMsg });
        return false;
      }
      const entered: boolean = await this.enterMeetingWithCredentials(
        res.data,
        micOn,
        camOn,
        e2eeRequired,
        resolvedKey
      );
      this.refreshProfileAndCatalog(this.authRevision);
      return entered;
    } finally {
      this.patchSnapshot({ actionBusy: false });
    }
  }

  public async joinMeeting(
    code: string,
    password: string,
    micOn: boolean,
    camOn: boolean,
    e2eeEnabled: boolean,
    e2eeKey: string
  ): Promise<boolean> {
    const session: AuthSession | null = this.snapshot.session;
    const cleanCode: string = code.trim();
    if (session === null || cleanCode.length === 0) {
      return false;
    }
    this.patchSnapshot({ actionBusy: true });
    try {
      const joinBody: Record<string, Object> = {};
      joinBody['userID'] = session.userId;
      joinBody['meetingID'] = cleanCode;
      if (password.length > 0) {
        joinBody['password'] = password;
      }
      const joinRes = await this.httpClient.postJson<LiveKitJoinCredentials>(
        OpenMeetingEndpoints.JOIN_MEETING,
        joinBody,
        (rec: Record<string, Object>) => OpenMeetingJsonParsers.parseLiveKitCredentials(rec, cleanCode)
      );
      if (!joinRes.ok) {
        this.patchSnapshot({ statusBannerText: joinRes.errMsg });
        return false;
      }

      let creds: LiveKitJoinCredentials | null = joinRes.data;
      if (creds === null || creds.livekitUrl.length === 0 || creds.livekitToken.length === 0) {
        const tokBody: Record<string, Object> = {};
        tokBody['meetingID'] = cleanCode;
        tokBody['userID'] = session.userId;
        const tokRes = await this.httpClient.postJson<LiveKitJoinCredentials>(
          OpenMeetingEndpoints.GET_MEETING_TOKEN,
          tokBody,
          (rec: Record<string, Object>) => OpenMeetingJsonParsers.parseLiveKitCredentials(rec, cleanCode)
        );
        if (!tokRes.ok || tokRes.data === null) {
          this.patchSnapshot({ statusBannerText: tokRes.errMsg });
          return false;
        }
        creds = tokRes.data;
      }

      return await this.enterMeetingWithCredentials(
        creds,
        micOn,
        camOn,
        e2eeEnabled || joinRes.data?.e2eeRequired === true,
        e2eeKey.trim()
      );
    } finally {
      this.patchSnapshot({ actionBusy: false });
    }
  }

  private async askForRoomKey(label: string): Promise<string> {
    if (this.requestRoomKey === null || !KernelNativeBridge.e2eeBackendAvailable()) {
      this.patchSnapshot({ statusBannerText: AppStrings.get('error_encrypted_join') });
      return '';
    }
    return (await this.requestRoomKey(label)).trim();
  }

  private async enterMeetingWithCredentials(
    creds: LiveKitJoinCredentials,
    micOn: boolean,
    camOn: boolean,
    e2eeEnabled: boolean,
    e2eePassphrase: string
  ): Promise<boolean> {
    const session: AuthSession = this.snapshot.session as AuthSession;
    if ((creds.e2eeRequired || e2eeEnabled) && !e2eePassphrase && this.snapshot.settings.presetE2eeKey.trim().length > 0) {
      e2eePassphrase = this.snapshot.settings.presetE2eeKey.trim();
    }
    if ((creds.e2eeRequired || e2eeEnabled) && !e2eePassphrase) {
      e2eePassphrase = await this.askForRoomKey(creds.title || creds.meetingId);
      if (!e2eePassphrase || this.snapshot.session !== session) return false;
    }
    try {
      if (this.activeCallId.length > 0 || this.snapshot.callSession !== null) {
        this.activeCallId = '';
        this.patchSnapshot({ callSession: null, callRoomHandle: 0 });
      }
      await this.meetingEngine.joinMeeting({
        meetingId: creds.meetingId,
        meetingNumber: creds.meetingNumber.length > 0 ? creds.meetingNumber : creds.meetingId,
        title: creds.title.length > 0 ? creds.title : creds.meetingId,
        livekitUrl: creds.livekitUrl,
        livekitToken: creds.livekitToken,
        localIdentity: session.userId,
        localName: session.nickname.length > 0 ? session.nickname : session.userId,
        hostIdentity: creds.hostUserId,
        initialMicOn: micOn,
        initialCameraOn: camOn,
        e2eeEnabled: e2eeEnabled || creds.e2eeRequired,
        e2eePassphrase: e2eePassphrase
      });
    } catch (_) {
      this.patchSnapshot({ statusBannerText: AppStrings.get(e2eeEnabled || creds.e2eeRequired ? 'error_encrypted_join' : 'error_media_join') });
      return false;
    }
    await this.continuousTask.ensureStarted(
      creds.title.length > 0 ? creds.title : creds.meetingId,
      creds.meetingNumber.length > 0 ? creds.meetingNumber : 'In Meeting',
      camOn,
      !micOn
    );
    this.lastMicTaskMuted = !micOn;
    this.networkBoost.activate(camOn, (_pathChanged: boolean) => {
      if (this.snapshot.session !== null && this.snapshot.session.imToken.length > 0) {
        this.eventStream.reconnectNow();
      }
    });
    const connectedAlready: boolean = this.meetingEngine.getState().connected;
    const consumeShareNonce: number =
      connectedAlready && this.pendingWirelessShareNonce > 0
        ? this.pendingWirelessShareNonce
        : 0;
    if (consumeShareNonce > 0) {
      this.pendingWirelessShareNonce = 0;
    }
    this.patchSnapshot({
      activeTab: 'meeting',
      activeRoute: consumeShareNonce > 0 ? AppSecondaryRoute.SHARE_CONSOLE : AppSecondaryRoute.NONE,
      inMeeting: true,
      shareAutoLaunchNonce: consumeShareNonce > 0 ? consumeShareNonce : undefined
    });
    this.assistantSession.resetForMeetingChange();
    this.syncMeetingAndCallPlatformState();
    return true;
  }

  public async leaveOrEndMeeting(endAllForRoom: boolean): Promise<void> {
    const liveStateId: string = this.meetingEngine.getState().meetingId;
    const snapId: string = this.snapshot.meetingState.meetingId;
    const callRoomId: string = this.snapshot.callSession !== null ? this.snapshot.callSession.roomName : '';
    const currentId: string = snapId.length > 0 ? snapId : (liveStateId.length > 0 ? liveStateId : callRoomId);
    const session: AuthSession | null = this.snapshot.session;
    const wasDirectCall: boolean = this.activeCallId.length > 0 || this.snapshot.callSession !== null;
    const prevCallId: string = this.activeCallId.length > 0
      ? this.activeCallId
      : (this.snapshot.callSession !== null ? this.snapshot.callSession.callId : '');
    if (wasDirectCall) {
      await this.ringtonePlayer.stop();
      this.activeCallId = '';
      this.lastReportedCallActiveId = '';
      this.lastReportedCallAudioMicOn = null;
      this.lastReportedCallAudioSpeakerOn = null;
      if (prevCallId.length > 0) {
        PushRegistrationStore.reportCallState(
          prevCallId,
          voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
        ).catch(() => {});
      }
    }
    this.networkBoost.deactivate();
    await this.pipAndSubWindow.cleanupAll();
    await this.shareFloatingController.hide();
    await this.meetingEngine.leaveMeeting(endAllForRoom ? 'host_ended' : 'user_left');

    if (session !== null && session.imToken.length > 0 && currentId.length > 0) {
      if (endAllForRoom) {
        const endBody: Record<string, Object> = {};
        endBody['meetingID'] = currentId;
        endBody['userID'] = session.userId;
        endBody['endType'] = 1;
        await this.httpClient.postJson<boolean>(
          OpenMeetingEndpoints.END_MEETING,
          endBody,
          (_r: Record<string, Object>) => true
        );
      } else {
        const leaveBody: Record<string, Object> = {};
        leaveBody['meetingID'] = currentId;
        leaveBody['userID'] = session.userId;
        await this.httpClient.postJson<boolean>(
          OpenMeetingEndpoints.LEAVE_MEETING,
          leaveBody,
          (_r: Record<string, Object>) => true
        );
      }
      this.refreshProfileAndCatalog(this.authRevision);
    }

    await this.continuousTask.stop();
    this.pendingWirelessShareNonce = 0;
    this.lastShareElapsedMs = 0;
    this.assistantSession.resetForMeetingChange();
    this.patchSnapshot({
      inMeeting: false,
      pipActive: false,
      landscapeShareRequested: false,
      shareAutoLaunchNonce: 0,
      callSession: wasDirectCall ? null : this.snapshot.callSession,
      callRoomHandle: wasDirectCall ? 0 : this.snapshot.callRoomHandle,
      activeRoute: AppSecondaryRoute.NONE,
      activeTab: 'home'
    });
    this.syncMeetingAndCallPlatformState();
  }

  private async bookMeeting(
    title: string,
    startTimeMs: number,
    durationMin: number,
    password: string,
    e2eeEnabled: boolean,
    repeatType: string = 'None',
    inviteeUserIds: Array<string> = []
  ): Promise<void> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null) {
      return;
    }
    const cleanRepeat: string = repeatType.trim().length > 0 ? repeatType.trim() : 'None';
    const creatorInfo: Record<string, Object> = {};
    creatorInfo['title'] = title;
    creatorInfo['scheduledTime'] = Math.floor(startTimeMs / 1000);
    creatorInfo['meetingDuration'] = Math.max(15, durationMin) * 60;
    creatorInfo['password'] = password;
    creatorInfo['timeZone'] = 'Asia/Shanghai';

    const setting: Record<string, Object> = {};
    setting['canParticipantsEnableCamera'] = true;
    setting['canParticipantsUnmuteMicrophone'] = true;
    setting['canParticipantsShareScreen'] = true;

    const repeatInfo: Record<string, Object> = {};
    repeatInfo['endDate'] = 0;
    repeatInfo['repeatTimes'] = 0;
    repeatInfo['repeatType'] = cleanRepeat;
    repeatInfo['uintType'] = '';
    repeatInfo['interval'] = cleanRepeat.toLowerCase() === 'none' ? 0 : 1;
    repeatInfo['repeatDaysOfWeek'] = [];

    const body: Record<string, Object> = {};
    body['creatorUserID'] = session.userId;
    body['creatorDefinedMeetingInfo'] = creatorInfo;
    body['setting'] = setting;
    body['repeatInfo'] = repeatInfo;
    if (inviteeUserIds.length > 0) {
      body['inviteeUserIDs'] = inviteeUserIds;
    }

    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.BOOK_MEETING,
      body,
      (_r: Record<string, Object>) => true, '', e2eeEnabled
    );
    await this.refreshProfileAndCatalog(this.authRevision);
  }

  private async updateScheduledMeeting(
    meetingId: string,
    title: string,
    startTimeMs: number,
    durationMin: number,
    password: string,
    repeatType: string,
    inviteeUserIds: Array<string>
  ): Promise<void> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null || meetingId.length === 0) {
      return;
    }
    const cleanRepeat: string = repeatType.trim().length > 0 ? repeatType.trim() : 'None';
    const repeatInfo: Record<string, Object> = {};
    repeatInfo['endDate'] = 0;
    repeatInfo['repeatTimes'] = 0;
    repeatInfo['repeatType'] = cleanRepeat;
    repeatInfo['uintType'] = '';
    repeatInfo['interval'] = cleanRepeat.toLowerCase() === 'none' ? 0 : 1;
    repeatInfo['repeatDaysOfWeek'] = [];

    const body: Record<string, Object> = {};
    body['meetingID'] = meetingId;
    body['updatingUserID'] = session.userId;
    body['title'] = title;
    body['scheduledTime'] = Math.floor(startTimeMs / 1000);
    body['meetingDuration'] = Math.max(15, durationMin) * 60;
    body['password'] = password;
    body['timeZone'] = 'Asia/Shanghai';
    body['repeatInfo'] = repeatInfo;
    body['inviteeUserIDs'] = inviteeUserIds;

    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.UPDATE_MEETING,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshProfileAndCatalog(this.authRevision);
  }

  private async fetchMeetingDetail(meetingId: string): Promise<ScheduledMeetingItem | null> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null || session.imToken.length === 0 || meetingId.length === 0) {
      return null;
    }
    const body: Record<string, Object> = {};
    body['meetingID'] = meetingId;
    body['userID'] = session.userId;
    const res = await this.httpClient.postJson<ScheduledMeetingItem | null>(
      OpenMeetingEndpoints.GET_MEETING,
      body,
      (rec: Record<string, Object>) => {
        const detailObj: Record<string, Object> =
          JsonFieldReader.obj(rec, 'meetingDetail') ?? JsonFieldReader.obj(rec, 'detail') ?? rec;
        return OpenMeetingJsonParsers.parseScheduledMeeting(detailObj);
      }
    );
    return res.ok ? res.data : null;
  }

  public async updateUserProfile(
    nickname: string,
    email: string,
    phone: string,
    signature: string
  ): Promise<boolean> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null || session.imToken.length === 0) {
      return false;
    }
    const body: Record<string, Object> = {};
    if (nickname.length > 0) body['nickname'] = nickname;
    body['email'] = email;
    body['phone'] = phone;
    body['signature'] = signature;
    const res = await this.httpClient.postJson<UserProfile>(
      OpenMeetingEndpoints.USER_UPDATE_PROFILE,
      body,
      OpenMeetingJsonParsers.parseUserProfile
    );
    if (!res.ok) {
      return false;
    }
    await this.refreshProfileAndCatalog(this.authRevision);
    return true;
  }

  private async cancelScheduledMeeting(meetingId: string): Promise<void> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null || meetingId.length === 0) {
      return;
    }
    const body: Record<string, Object> = {};
    body['meetingID'] = meetingId;
    body['userID'] = session.userId;
    body['endType'] = 0;
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.END_MEETING,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshProfileAndCatalog(this.authRevision);
  }

  // --- Contacts & OrgTree ---

  public getContactsCallbacks(): ContactsCallbacks {
    return {
      onSearchChange: (query: string) => {
        this.handleContactSearch(query);
      },
      onRefresh: () => {
        this.refreshContactsAndOrg(this.authRevision);
      },
      onSendFriendRequest: (targetAccountOrId: string, remark: string) => {
        this.sendFriendRequest(targetAccountOrId, remark);
      },
      onRespondFriendRequest: (requestId: string, accept: boolean) => {
        this.respondFriendRequest(requestId, accept);
      },
      onToggleStarred: (userId: string, starred: boolean) => {
        this.toggleStarredContact(userId, starred);
      },
      onUpdateRemark: (userId: string, remark: string) => {
        this.updateContactRemark(userId, remark);
      },
      onToggleOrgFolder: (deptId: string) => {
        this.orgTreeModel.toggleDepartment(deptId);
        if (this.orgTreeModel.isExpanded(deptId) && this.orgTreeModel.getDepartmentLoadedCount(deptId) === 0) {
          this.loadDeptMembersPage(deptId, false);
        }
      },
      onStartCall: (targetUserId: string, targetName: string, callType: CallType) => {
        this.startDirectCall(targetUserId, targetName, callType);
      },
      onInviteToMeeting: (targetUserId: string) => {
        this.inviteContactToCurrentMeeting(targetUserId);
      },
      onRemoveContact: (userId: string) => {
        this.removeContactRelation(userId);
      },
      onManageGroup: async (action: string, groupId: string, name: string): Promise<void> => {
        await this.manageContactGroup(action, groupId, name);
      },
      onUpdateContactGroups: (userId: string, groupIds: Array<string>) => {
        this.updateContactGroups(userId, groupIds);
      },
      onLoadDeptMembers: (deptId: string, loadMore: boolean) => {
        this.loadDeptMembersPage(deptId, loadMore);
      },
      onRemoteDirectorySearch: async (query: string): Promise<Array<ContactUser>> => {
        return this.searchRemoteDirectory(query);
      },
      onVisibleContactsChanged: (visibleUserIds: Array<string>) => {
        const allIds: Array<string> = [];
        const friends: Array<ContactUser> = this.snapshot.directory.friends;
        for (let i: number = 0; i < friends.length; i++) {
          allIds.push(friends[i].userId);
        }
        this.watchVisibleContacts(visibleUserIds, allIds);
      }
    };
  }

  private clearSessionTimers(): void {
    if (this.sinceSeqFlushTimerId >= 0) {
      clearTimeout(this.sinceSeqFlushTimerId);
      this.sinceSeqFlushTimerId = -1;
    }
    if (this.contactSearchTimerId >= 0) {
      clearTimeout(this.contactSearchTimerId);
      this.contactSearchTimerId = -1;
    }
    if (this.historySaveTimerId >= 0) {
      clearTimeout(this.historySaveTimerId);
      this.historySaveTimerId = -1;
    }
    if (this.autoMinutesDebounceTimerId >= 0) {
      clearTimeout(this.autoMinutesDebounceTimerId);
      this.autoMinutesDebounceTimerId = -1;
    }
  }

  public destroy(): void {
    this.flushAiHistoryNow();
    this.clearSessionTimers();
    this.cancelAiMeetingMinutes();
    if (this.voiceInputUnsub !== null) {
      this.voiceInputUnsub();
      this.voiceInputUnsub = null;
    }
    this.voiceInputController.release().catch(() => {});
    this.abortPendingProbes();
    this.callNotification.unregisterDeclineReceiver();
    this.pushStore.onWakeSignal = null;
  }

  public onHostDestroy(): void {
    this.destroy();
  }

  private resolveActiveAccountScope(): AccountScope | null {
    if (this.cachedAccountScope !== null) {
      return this.cachedAccountScope;
    }
    const session: AuthSession | null = this.snapshot.session;
    if (session === null) {
      return null;
    }
    this.cachedAccountScope = AccountScope.create(session.serverBaseUrl, session.userId);
    return this.cachedAccountScope;
  }

  private scheduleSinceSeqFlush(): void {
    if (this.sinceSeqFlushTimerId >= 0) {
      return;
    }
    this.sinceSeqFlushTimerId = setTimeout(() => {
      this.sinceSeqFlushTimerId = -1;
      this.flushPendingSinceSeq().catch(() => {});
    }, 2000);
  }

  private async flushPendingSinceSeq(): Promise<void> {
    if (this.sinceSeqFlushTimerId >= 0) {
      clearTimeout(this.sinceSeqFlushTimerId);
      this.sinceSeqFlushTimerId = -1;
    }
    const seq: number = this.pendingSinceSeq;
    const scope: AccountScope | null = this.resolveActiveAccountScope();
    if (scope === null || seq <= this.lastFlushedSinceSeq) {
      return;
    }
    this.lastFlushedSinceSeq = seq;
    try {
      await this.contactsCache.saveSinceSeq(scope, seq);
    } catch (_err) {
    }
  }

  private handleContactSearch(query: string): void {
    this.patchSnapshot({ contactSearchQuery: query });
    if (this.contactSearchTimerId >= 0) {
      clearTimeout(this.contactSearchTimerId);
    }
    const rev: number = this.authRevision;
    this.contactSearchTimerId = setTimeout(() => {
      this.contactSearchTimerId = -1;
      if (rev !== this.authRevision) {
        return;
      }
      this.orgTreeModel.setSearchFilter(query);
      this.applyFilteredContacts(query, false);
    }, 120);
  }

  private applyFilteredContacts(query: string, updateStarred: boolean = true): void {
    const q: string = query.trim().toLowerCase();
    const filtered: Array<ContactUser> = [];
    const starred: Array<ContactUser> = [];
    const friends: Array<ContactUser> = this.snapshot.directory.friends;
    for (let i: number = 0; i < friends.length; i++) {
      const f = friends[i];
      if (updateStarred && this.starredIds.has(f.userId)) {
        starred.push(f);
      }
      if (
        q.length === 0 ||
        f.nickname.toLowerCase().includes(q) ||
        f.remark.toLowerCase().includes(q) ||
        f.userId.toLowerCase().includes(q) ||
        f.departmentName.toLowerCase().includes(q)
      ) {
        filtered.push(f);
      }
    }
    this.contactsDataSource.updateItems(
      filtered,
      (u: ContactUser) => u.userId,
      (a: ContactUser, b: ContactUser) =>
        a.userId === b.userId && a.remark === b.remark && a.nickname === b.nickname
    );
    if (updateStarred) {
      this.starredDataSource.updateItems(
        starred,
        (u: ContactUser) => u.userId,
        (a: ContactUser, b: ContactUser) => a.userId === b.userId && a.remark === b.remark
      );
    }
  }

  private applyContactsAndTree(dir: ContactDirectorySnapshot, tree: OrgTreeModel): void {
    this.latestOrgTree = tree;
    this.patchSnapshot({ directory: dir });
    this.applyFilteredContacts(this.snapshot.contactSearchQuery, true);
    this.friendRequestsDataSource.updateItems(
      dir.friendRequests,
      (r: FriendRequestItem) => r.requestId,
      (a: FriendRequestItem, b: FriendRequestItem) =>
        a.requestId === b.requestId && a.handleResult === b.handleResult
    );
    this.orgTreeModel.setTree(tree, true);
  }

  private async refreshContactsAndOrg(rev: number): Promise<void> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null || session.imToken.length === 0) {
      return;
    }
    if (this.inFlightContactsRefresh !== null && this.inFlightContactsRev === rev) {
      return this.inFlightContactsRefresh;
    }
    const runPromise: Promise<void> = (async () => {
      this.patchSnapshot({ contactsBusy: true });
      try {
        const emptyReqBody: Record<string, Object> = {};
        const snapPromise = this.httpClient.postJson<ContactDirectorySnapshot>(
          OpenMeetingEndpoints.CONTACT_SYNC_SNAPSHOT,
          emptyReqBody,
          OpenMeetingJsonParsers.parseContactSnapshot
        );
        const treePromise = this.httpClient.postJson<OrgTreeModel>(
          OpenMeetingEndpoints.DIRECTORY_GET_ORG_TREE,
          emptyReqBody,
          OpenMeetingJsonParsers.parseOrgTree
        );
        const reqPromise = this.httpClient.postJson<Array<FriendRequestItem>>(
          OpenMeetingEndpoints.CONTACT_LIST_REQUESTS,
          emptyReqBody,
          OpenMeetingJsonParsers.parseFriendRequestList
        );
        const snapRes = await snapPromise;
        const treeRes = await treePromise;
        const reqRes = await reqPromise;
        if (rev !== this.authRevision) {
          return;
        }
        const nextDir: ContactDirectorySnapshot =
          snapRes.ok && snapRes.data !== null ? snapRes.data : this.snapshot.directory;
        if (reqRes.ok && reqRes.data !== null && reqRes.data.length > 0) {
          nextDir.friendRequests = reqRes.data;
        }
        const nextTree: OrgTreeModel =
          treeRes.ok && treeRes.data !== null ? treeRes.data : this.orgTreeModel.getTree();
        this.applyContactsAndTree(nextDir, nextTree);

        const watchIds: Array<string> = [];
        for (let i: number = 0; i < nextDir.friends.length; i++) {
          watchIds.push(nextDir.friends[i].userId);
        }
        this.watchVisibleContacts(watchIds.slice(0, 40), watchIds);

        try {
          const scope: AccountScope | null = this.resolveActiveAccountScope();
          if (scope !== null) {
            await this.contactsCache.saveSnapshot(scope, nextDir, nextTree);
          }
        } catch (_cacheErr) {
        }
      } finally {
        if (rev === this.authRevision) {
          this.patchSnapshot({ contactsBusy: false });
        }
      }
    })();
    this.inFlightContactsRefresh = runPromise;
    this.inFlightContactsRev = rev;
    try {
      await runPromise;
    } finally {
      if (this.inFlightContactsRefresh === runPromise) {
        this.inFlightContactsRefresh = null;
        this.inFlightContactsRev = -1;
      }
    }
  }

  private async sendFriendRequest(targetAccountOrId: string, remark: string): Promise<void> {
    const body: Record<string, Object> = {};
    body['toUserID'] = targetAccountOrId.trim();
    if (remark.trim().length > 0) {
      body['greeting'] = remark.trim();
    }
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_SEND_REQUEST,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.authRevision);
  }

  private async respondFriendRequest(requestId: string, accept: boolean): Promise<void> {
    const body: Record<string, Object> = {};
    body['requestID'] = requestId;
    body['accept'] = accept;
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_HANDLE_REQUEST,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.authRevision);
  }

  private async toggleStarredContact(userId: string, starred: boolean): Promise<void> {
    if (starred) {
      this.starredIds.add(userId);
    } else {
      this.starredIds.delete(userId);
    }
    this.applyFilteredContacts(this.snapshot.contactSearchQuery);
    const body: Record<string, Object> = {};
    body['targetUserID'] = userId;
    body['isFavorite'] = starred;
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_UPSERT_RELATION,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.authRevision);
  }

  private async updateContactRemark(userId: string, remark: string): Promise<void> {
    const body: Record<string, Object> = {};
    body['targetUserID'] = userId;
    body['remark'] = remark;
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_UPSERT_RELATION,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.authRevision);
  }

  private async removeContactRelation(userId: string): Promise<void> {
    if (userId.trim().length === 0) {
      return;
    }
    const body: Record<string, Object> = {};
    body['targetUserID'] = userId.trim();
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_REMOVE_RELATION,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.authRevision);
  }

  private async manageContactGroup(
    action: string,
    groupId: string,
    name: string,
    sortOrder: number = 0
  ): Promise<void> {
    const body: Record<string, Object> = {};
    body['action'] = action;
    body['sortOrder'] = sortOrder;
    if (groupId.trim().length > 0) {
      body['groupID'] = groupId.trim();
    }
    if (name.trim().length > 0) {
      body['name'] = name.trim();
    }
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_MANAGE_GROUP,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.authRevision);
  }

  private async updateContactBlocked(userId: string, blocked: boolean): Promise<void> {
    const body: Record<string, Object> = {};
    body['targetUserID'] = userId;
    body['isBlocked'] = blocked;
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_UPSERT_RELATION,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.authRevision);
  }

  private async updateContactGroups(userId: string, groupIds: Array<string>): Promise<void> {
    const body: Record<string, Object> = {};
    body['targetUserID'] = userId;
    body['groupIDs'] = groupIds;
    body['hasGroupIDs'] = true;
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_UPSERT_RELATION,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.authRevision);
  }

  private async loadDeptMembersPage(deptId: string, loadMore: boolean): Promise<void> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null || session.imToken.length === 0 || deptId.length === 0) {
      return;
    }
    const offset: number = loadMore ? this.orgTreeModel.getDepartmentLoadedCount(deptId) : 0;
    const limit: number = 50;
    this.orgTreeModel.setDepartmentLoading(deptId, true);
    const body: Record<string, Object> = {};
    body['deptID'] = deptId;
    body['offset'] = offset;
    body['limit'] = limit;
    const res = await this.httpClient.postJson<DeptMembersPageResult>(
      OpenMeetingEndpoints.DIRECTORY_GET_DEPT_MEMBERS,
      body,
      (rec: Record<string, Object>) => OpenMeetingJsonParsers.parseDeptMembersPage(rec, deptId, '')
    );
    if (!res.ok || res.data === null) {
      this.orgTreeModel.setDepartmentLoading(deptId, false);
      return;
    }
    if (res.data.restricted) {
      this.orgTreeModel.setDepartmentRestricted(deptId);
      return;
    }
    const orgMembers: Array<OrgMember> = [];
    for (let i: number = 0; i < res.data.members.length; i++) {
      const c: ContactUser = res.data.members[i];
      orgMembers.push({
        userId: c.userId,
        nickname: c.nickname,
        faceUrl: c.faceUrl,
        departmentId: deptId,
        departmentName: c.departmentName,
        position: c.position,
        email: c.email,
        phoneNumber: c.phoneNumber,
        order: offset + i
      });
    }
    const hasMore: boolean =
      (res.data.total > 0 && offset + res.data.receivedCount < res.data.total) ||
      (res.data.total < 0 && res.data.receivedCount >= limit);
    this.orgTreeModel.mergeDepartmentMembers(deptId, orgMembers, loadMore, hasMore);
  }

  private async searchRemoteDirectory(query: string): Promise<Array<ContactUser>> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null || session.imToken.length === 0 || query.trim().length < 2) {
      return [];
    }
    const body: Record<string, Object> = {};
    body['keyword'] = query.trim();
    body['offset'] = 0;
    body['limit'] = 30;
    const res = await this.httpClient.postJson<Array<ContactUser>>(
      OpenMeetingEndpoints.DIRECTORY_SEARCH,
      body,
      OpenMeetingJsonParsers.parseDirectoryUsers
    );
    return res.ok && res.data !== null ? res.data : [];
  }

  // --- 1v1 Call Signaling ---

  public async startDirectCall(targetUserId: string, targetName: string, callType: CallType): Promise<boolean> {
    const session: AuthSession | null = this.snapshot.session;
    const cleanTarget: string = targetUserId.trim();
    if (session === null || session.imToken.length === 0 || cleanTarget.length === 0) {
      return false;
    }
    const callBody: Record<string, Object> = {};
    callBody['calleeUserID'] = cleanTarget;
    callBody['mode'] = 'direct';
    callBody['e2eeRequired'] = this.snapshot.settings.e2eeEnabled;
    callBody['mediaType'] = callType === CallType.VIDEO ? 'video' : 'audio';

    const res = await this.httpClient.postJson<Record<string, Object>>(
      OpenMeetingEndpoints.CALL_START,
      callBody,
      (rec: Record<string, Object>) => rec
    );
    if (!res.ok || res.data === null) {
      return false;
    }
    const sessObj: Record<string, Object> = JsonFieldReader.obj(res.data, 'session') ?? res.data;
    const callId: string = JsonFieldReader.str(sessObj, 'callID', `call_${Date.now()}`);
    const lkObj: Record<string, Object> | null = JsonFieldReader.obj(res.data, 'liveKit');
    const lkUrl: string = lkObj !== null ? JsonFieldReader.str(lkObj, 'url') : '';
    const lkTok: string = lkObj !== null ? JsonFieldReader.str(lkObj, 'token') : '';
    const e2eeReq: boolean = this.snapshot.settings.e2eeEnabled || JsonFieldReader.bool(sessObj, 'e2eeRequired', false);

    const activeCall: CallSession = {
      callId: callId,
      roomName: JsonFieldReader.str(sessObj, 'meetingID'),
      livekitUrl: lkUrl,
      livekitToken: lkTok,
      e2eeRequired: e2eeReq,
      e2eeEnabled: e2eeReq,
      peerUserId: cleanTarget,
      peerNickname: targetName,
      peerFaceUrl: '',
      callType: callType,
      phase: CallPhase.OUTGOING_RINGING,
      isIncoming: false,
      startedAtMs: Date.now(),
      connectedAtMs: 0,
      endReason: ''
    };
    this.patchSnapshot({ callSession: activeCall });
    if (this.callCoordinator !== null) {
      try {
        const outEvt: Record<string, Object> = {};
        outEvt['type'] = 'call.outgoing';
        outEvt['callID'] = callId;
        outEvt['calleeUserID'] = cleanTarget;
        outEvt['callerUserID'] = session.userId;
        outEvt['mediaType'] = callType === CallType.VIDEO ? 'video' : 'audio';
        this.callCoordinator.reduceJson(JSON.stringify(outEvt), Date.now());
      } catch (_cErr) {}
    }
    this.syncMeetingAndCallPlatformState();
    return true;
  }

  public watchVisibleContacts(viewportIds: Array<string>, fixedIds: Array<string> = []): void {
    const mergedFixed: Array<string> = fixedIds.length > 0 ? fixedIds : viewportIds;
    if (this.presenceCoordinator !== null) {
      try {
        const pObj: Record<string, Object> = {};
        pObj['ids'] = mergedFixed;
        this.presenceCoordinator.applyJson(JSON.stringify(pObj));
      } catch (_pErr) {}
    }
    this.eventStream.sendPresenceWatch(mergedFixed, viewportIds);
  }

  private async inviteContactToCurrentMeeting(
    targetUserId: string,
    mediaType: string = 'video'
  ): Promise<boolean> {
    const cleanTarget: string = targetUserId.trim();
    if (!this.snapshot.inMeeting || this.snapshot.meetingState.meetingId.length === 0 || cleanTarget.length === 0) {
      return false;
    }
    const cleanMedia: string = mediaType.trim().toLowerCase() === 'audio' ? 'audio' : 'video';
    const body: Record<string, Object> = {};
    body['calleeUserID'] = cleanTarget;
    body['mode'] = 'meeting_invite';
    body['mediaType'] = cleanMedia;
    body['meetingID'] = this.snapshot.meetingState.meetingId;
    const res = await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CALL_START,
      body,
      (_r: Record<string, Object>) => true
    );
    return res.ok;
  }

  public async acceptIncomingCall(callId: string): Promise<void> {
    const banner: IncomingCallBannerState | null = this.snapshot.incomingBanner;
    const session: AuthSession | null = this.snapshot.session;
    if (session === null) {
      return;
    }
    await this.ringtonePlayer.stop();
    await this.callNotification.cancel();

    const body: Record<string, Object> = {};
    body['callID'] = callId;
    const res = await this.httpClient.postJson<Record<string, Object>>(
      OpenMeetingEndpoints.CALL_ACCEPT,
      body,
      (rec: Record<string, Object>) => rec
    );
    if (!res.ok || res.data === null) {
      this.patchSnapshot({ incomingBanner: null });
      this.syncMeetingAndCallPlatformState();
      return;
    }
    const sessObj: Record<string, Object> = JsonFieldReader.obj(res.data, 'session') ?? res.data;
    const creds: LiveKitJoinCredentials = OpenMeetingJsonParsers.parseLiveKitCredentials(
      res.data,
      JsonFieldReader.str(sessObj, 'meetingID')
    );

    const callType: CallType = banner !== null ? banner.callType : CallType.VIDEO;
    const peerId: string = banner !== null ? banner.callerUserId : JsonFieldReader.str(sessObj, 'callerUserID');
    const peerName: string = banner !== null ? banner.callerName : JsonFieldReader.str(sessObj, 'callerNickname', peerId);
    const invMode: string = JsonFieldReader.str(sessObj, 'mode').trim().toLowerCase();
    const isMeetingInv: boolean = (banner !== null && banner.isMeetingInvite === true) || invMode === 'meeting_invite';
    const invTitle: string = banner !== null && banner.meetingTitle !== undefined && banner.meetingTitle.length > 0
      ? banner.meetingTitle
      : JsonFieldReader.str(sessObj, 'meetingTitle', JsonFieldReader.str(sessObj, 'title'));

    const connectingSession: CallSession = {
      callId: callId,
      roomName: creds.meetingId,
      livekitUrl: creds.livekitUrl,
      livekitToken: creds.livekitToken,
      e2eeRequired: creds.e2eeRequired,
      e2eeEnabled: creds.e2eeRequired,
      isMeetingInvite: isMeetingInv,
      meetingTitle: invTitle,
      peerUserId: peerId,
      peerNickname: peerName,
      peerFaceUrl: banner !== null ? banner.callerFaceUrl : '',
      callType: callType,
      phase: CallPhase.CONNECTING,
      isIncoming: true,
      startedAtMs: Date.now(),
      connectedAtMs: 0,
      endReason: ''
    };

    this.patchSnapshot({
      incomingBanner: null,
      callSession: connectingSession
    });
    await this.connectCall(connectingSession, session);
  }

  private async connectCall(call: CallSession, session: AuthSession): Promise<void> {
    const key: string = call.e2eeRequired ? await this.askForRoomKey(call.peerNickname) : '';
    if (this.snapshot.callSession?.callId !== call.callId || this.snapshot.session !== session) return;
    if (this.snapshot.inMeeting) {
      await this.leaveOrEndMeeting(false);
    }
    this.activeCallId = call.callId;
    try {
      await this.meetingEngine.joinMeeting({
        meetingId: call.roomName, meetingNumber: call.roomName, title: call.peerNickname,
        livekitUrl: call.livekitUrl, livekitToken: call.livekitToken,
        localIdentity: session.userId, localName: session.nickname || session.userId,
        hostIdentity: call.isIncoming ? call.peerUserId : session.userId,
        initialMicOn: true, initialCameraOn: call.callType === CallType.VIDEO,
        e2eeEnabled: call.e2eeRequired, e2eePassphrase: key
      });
    } catch (_) {
      if (this.snapshot.callSession?.callId === call.callId) {
        this.activeCallId = '';
        await this.hangupCall();
        this.patchSnapshot({ statusBannerText: AppStrings.get(call.e2eeRequired ? 'error_encrypted_join' : 'error_media_join') });
      }
      return;
    }
    if (this.snapshot.callSession?.callId !== call.callId) return;
    await this.continuousTask.ensureStarted(
      call.peerNickname.length > 0 ? call.peerNickname : call.peerUserId,
      call.callType === CallType.VIDEO ? 'Video Call' : 'Audio Call',
      call.callType === CallType.VIDEO,
      false
    );
    this.lastMicTaskMuted = false;
    this.networkBoost.activate(call.callType === CallType.VIDEO, (_pathChanged: boolean) => {
      if (this.snapshot.session !== null && this.snapshot.session.imToken.length > 0) {
        this.eventStream.reconnectNow();
      }
    });
    this.syncMeetingAndCallPlatformState();
  }

  public async declineIncomingCall(callId: string): Promise<void> {
    await this.ringtonePlayer.stop();
    await this.callNotification.cancel();
    if (this.systemVoipUiCallId === callId) {
      this.systemVoipUiCallId = '';
    }
    PushRegistrationStore.reportCallState(
      callId,
      voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
    ).catch(() => {});
    if (this.callCoordinator !== null) {
      try {
        const decEvt: Record<string, Object> = {};
        decEvt['type'] = 'call.rejected';
        decEvt['callID'] = callId;
        this.callCoordinator.reduceJson(JSON.stringify(decEvt), Date.now());
      } catch (_cErr) {}
    }
    this.patchSnapshot({ incomingBanner: null });
    const body: Record<string, Object> = {};
    body['callID'] = callId;
    body['reason'] = 'declined';
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CALL_REJECT,
      body,
      (_r: Record<string, Object>) => true
    );
    this.syncMeetingAndCallPlatformState();
  }

  public async hangupCall(): Promise<void> {
    const active: CallSession | null = this.snapshot.callSession;
    await this.ringtonePlayer.stop();
    const hadActiveCall: boolean = this.activeCallId.length > 0;
    this.activeCallId = '';
    this.lastReportedCallActiveId = '';
    this.lastReportedCallAudioMicOn = null;
    this.lastReportedCallAudioSpeakerOn = null;
    if (hadActiveCall) {
      this.networkBoost.deactivate();
      await this.meetingEngine.leaveMeeting('call_ended');
    }
    if (active !== null && active.callId.length > 0) {
      if (this.systemVoipUiCallId === active.callId) {
        this.systemVoipUiCallId = '';
      }
      PushRegistrationStore.reportCallState(
        active.callId,
        voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
      ).catch(() => {});
      if (this.callCoordinator !== null) {
        try {
          const endEvt: Record<string, Object> = {};
          endEvt['type'] = active.phase === CallPhase.OUTGOING_RINGING ? 'call.cancelled' : 'call.rejected';
          endEvt['callID'] = active.callId;
          this.callCoordinator.reduceJson(JSON.stringify(endEvt), Date.now());
        } catch (_cErr) {}
      }
      const endpoint: string = active.phase === CallPhase.OUTGOING_RINGING
        ? OpenMeetingEndpoints.CALL_CANCEL
        : OpenMeetingEndpoints.CALL_REJECT;
      const body: Record<string, Object> = {};
      body['callID'] = active.callId;
      body['reason'] = 'hangup';
      this.httpClient.postJson<boolean>(endpoint, body, (_r: Record<string, Object>) => true);
    }
    this.patchSnapshot({
      callSession: null,
      callRoomHandle: 0
    });
    if (!this.snapshot.inMeeting) {
      await this.continuousTask.stop();
    }
    this.syncMeetingAndCallPlatformState();
  }

  public toggleCallMic(): void {
    this.meetingEngine.toggleMicrophone(true);
  }

  public toggleCallSpeaker(): void {
    this.meetingEngine.toggleSpeaker();
  }

  public toggleCallCamera(): void {
    this.meetingEngine.toggleCamera(true);
  }

  private handleUserStreamEvent(evt: UserStreamEvent): void {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null) {
      return;
    }
    if (evt.seq > 0 && evt.seq > this.pendingSinceSeq) {
      this.pendingSinceSeq = evt.seq;
      this.scheduleSinceSeqFlush();
    }

    if (evt.kind === UserStreamEventKind.SESSION_KICKED || evt.kind === UserStreamEventKind.SESSION_AUTH_REJECTED) {
      this.pushStore.clearSyncedFingerprint().catch(() => {});
      this.handleSessionRevoked(evt.reason);
      return;
    }

    if (evt.kind === UserStreamEventKind.HELLO) {
      this.pushStore.syncToServer(this.httpClient, session.userId, session.serverBaseUrl).catch(() => {});
      if (evt.syncResetRequired) {
        this.refreshProfileAndCatalog(this.authRevision);
        this.refreshContactsAndOrg(this.authRevision);
      }
      if (evt.callInvite !== null) {
        this.presentIncomingCallInvite(evt.callInvite, evt.rawPayloadJson);
      }
      return;
    }

    if (evt.kind === UserStreamEventKind.PRESENCE_BATCH && evt.presenceItems.length > 0) {
      const nextMap: Map<string, ContactPresenceEntry> = new Map<string, ContactPresenceEntry>();
      this.snapshot.presence.entries.forEach((v: ContactPresenceEntry, k: string) => {
        nextMap.set(k, v);
      });
      for (let i: number = 0; i < evt.presenceItems.length; i++) {
        const entry = evt.presenceItems[i];
        nextMap.set(entry.userId, entry);
      }
      this.patchSnapshot({
        presence: new ContactPresenceSnapshot(nextMap, Date.now())
      });
      return;
    }

    if (
      evt.kind === UserStreamEventKind.CONTACT_RELATION_UPDATED ||
      evt.kind === UserStreamEventKind.CONTACT_REQUEST_RECEIVED ||
      evt.kind === UserStreamEventKind.CONTACT_REQUEST_HANDLED ||
      evt.kind === UserStreamEventKind.ORG_TREE_UPDATED
    ) {
      this.refreshContactsAndOrg(this.authRevision);
      return;
    }

    if (evt.kind === UserStreamEventKind.MEETING_INVITED) {
      this.refreshProfileAndCatalog(this.authRevision);
      return;
    }

    if (evt.kind === UserStreamEventKind.CALL_INCOMING && evt.callInvite !== null) {
      this.presentIncomingCallInvite(evt.callInvite, evt.rawPayloadJson);
      return;
    }

    if (evt.kind === UserStreamEventKind.CALL_ACCEPTED && evt.callInvite !== null) {
      if (this.callCoordinator !== null && evt.rawPayloadJson.length > 0) {
        try {
          this.callCoordinator.reduceJson(evt.rawPayloadJson, Date.now());
        } catch (_cErr) {}
      }
      const current: CallSession | null = this.snapshot.callSession;
      if (current?.phase === CallPhase.OUTGOING_RINGING && current.callId === evt.callInvite.callId) {
        const connecting: CallSession = {
          callId: current.callId,
          roomName: evt.callInvite.roomName.length > 0 ? evt.callInvite.roomName : current.roomName,
          livekitUrl: evt.callInvite.livekitUrl.length > 0 ? evt.callInvite.livekitUrl : current.livekitUrl,
          livekitToken: evt.callInvite.livekitToken.length > 0 ? evt.callInvite.livekitToken : current.livekitToken,
          e2eeRequired: current.e2eeRequired || evt.callInvite.e2eeRequired,
          peerUserId: current.peerUserId,
          peerNickname: current.peerNickname,
          peerFaceUrl: current.peerFaceUrl,
          callType: current.callType,
          phase: CallPhase.CONNECTING,
          isIncoming: false,
          startedAtMs: current.startedAtMs,
          connectedAtMs: 0,
          endReason: ''
        };
        this.patchSnapshot({ callSession: connecting });
        if (connecting.livekitUrl.length > 0 && connecting.livekitToken.length > 0) {
          this.connectCall(connecting, session);
        }
        this.syncMeetingAndCallPlatformState();
      }
      return;
    }

    if (
      evt.kind === UserStreamEventKind.CALL_CANCELLED ||
      evt.kind === UserStreamEventKind.CALL_REJECTED ||
      evt.kind === UserStreamEventKind.CALL_TIMEOUT
    ) {
      if (this.callCoordinator !== null && evt.rawPayloadJson.length > 0) {
        try {
          this.callCoordinator.reduceJson(evt.rawPayloadJson, Date.now());
        } catch (_cErr) {}
      }
      const invId: string = evt.callInvite !== null ? evt.callInvite.callId : '';
      const clearIncoming: boolean =
        this.snapshot.incomingBanner !== null &&
        (invId.length === 0 || this.snapshot.incomingBanner.callId === invId);
      const clearSession: boolean =
        this.snapshot.callSession !== null &&
        (invId.length === 0 || this.snapshot.callSession.callId === invId);
      if (clearIncoming || clearSession) {
        const endCallId: string = invId.length > 0
          ? invId
          : (this.snapshot.callSession !== null ? this.snapshot.callSession.callId : (this.snapshot.incomingBanner !== null ? this.snapshot.incomingBanner.callId : ''));
        if (endCallId.length > 0) {
          if (this.systemVoipUiCallId === endCallId) {
            this.systemVoipUiCallId = '';
          }
          PushRegistrationStore.reportCallState(
            endCallId,
            voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
          ).catch(() => {});
        }
        if (clearSession) {
          this.activeCallId = '';
          this.lastReportedCallActiveId = '';
          this.lastReportedCallAudioMicOn = null;
          this.lastReportedCallAudioSpeakerOn = null;
          this.networkBoost.deactivate();
          this.meetingEngine.leaveMeeting('remote_ended');
        }
        this.patchSnapshot({
          incomingBanner: clearIncoming ? null : this.snapshot.incomingBanner,
          callSession: clearSession ? null : this.snapshot.callSession
        });
        this.syncMeetingAndCallPlatformState();
      }
    }
  }

  // --- Settings & Diagnostics & Update ---

  public getSettingsCallbacks(): SettingsCallbacks {
    return {
      onUpdateSettings: (next: UserSettings) => {
        this.handleUpdateSettings(next);
      },
      onSelectAppearance: (mode: AppearanceMode) => {
        const next: UserSettings = copyUserSettings(this.snapshot.settings);
        next.appearanceMode = mode;
        this.handleUpdateSettings(next);
      },
      onSelectLanguage: (lang: AppLanguage) => {
        const next: UserSettings = copyUserSettings(this.snapshot.settings);
        next.appLanguage = lang;
        this.handleUpdateSettings(next);
      },
      onLogout: () => {
        this.performLogout('');
      },
      onFetchAiModels: async (endpoint: string, apiKey: string): Promise<string[]> => {
        return this.fetchAiModels(endpoint, apiKey);
      },
      onCheckUpdate: () => {
        this.checkForUpdates();
      },
      onExportDiagnostics: () => {
        this.exportRedactedDiagnostics();
      },
      onOpenAiMinutesHistory: () => {
        this.patchSnapshot({
          activeTab: 'home',
          activeRoute: AppSecondaryRoute.NONE,
          openMinutesHistorySignal: this.snapshot.openMinutesHistorySignal + 1
        });
      },
      onUpdateProfile: async (
        nickname: string,
        email: string,
        phone: string,
        signature: string
      ): Promise<boolean> => {
        return this.updateUserProfile(nickname, email, phone, signature);
      },
      onUpdateShareConfig: (next: SettingsShareProtectionConfig) => {
        this.updateShareOptions({
          captureSystemAudio: next.captureSystemAudio,
          privacyMode: next.privacyMode,
          callProtection: next.callProtection,
          floatingBar: next.floatingBar,
          highClarity: next.highClarity,
          skipPromptNextTime: next.skipPromptNextTime
        });
      },
      onTriggerUpdateAction: () => {
        this.triggerUpdateAction();
      },
      onCancelUpdate: () => {
        this.cancelUpdateDownload();
      },
      onSaveProfileSecret: (
        scope: AiSettingsProfileScope,
        profileId: string,
        secret: string,
        policy: AiSecretStoragePolicy
      ) => {
        this.saveProfileSecret(scope, profileId, secret, policy).catch(() => {});
      },
      onClearProfileSecret: (scope: AiSettingsProfileScope, profileId: string) => {
        this.clearProfileSecret(scope, profileId).catch(() => {});
      },
      onChangeSecretPolicy: (
        scope: AiSettingsProfileScope,
        profileId: string,
        policy: AiSecretStoragePolicy
      ) => {
        this.changeSecretPolicy(scope, profileId, policy).catch(() => {});
      },
      onSelectProfile: (scope: AiSettingsProfileScope, id: string) => {
        this.selectProfile(scope, id).catch(() => {});
      },
      onCreateProfile: (scope: AiSettingsProfileScope) => {
        this.createProfile(scope).catch(() => {});
      },
      onDuplicateProfile: (scope: AiSettingsProfileScope, id: string) => {
        this.duplicateProfile(scope, id).catch(() => {});
      },
      onDeleteProfile: (scope: AiSettingsProfileScope, id: string) => {
        this.deleteProfile(scope, id).catch(() => {});
      },
      onProbeChat: (profile: AiAgentProfile, draftKey?: string) => {
        this.probeChatProfile(profile, draftKey).catch(() => {});
      },
      onProbeSpeech: (endpointUrl: string, model: string, draftKey?: string) => {
        this.probeSpeechProfile(endpointUrl, model, draftKey).catch(() => {});
      },
      onClearAiHistory: () => {
        this.clearCurrentAccountAiHistory();
      },
      onNavigateBackToCaller: () => {
        this.returnFromAiSettingsToCaller();
      },
      onConsumeNavRequest: () => {
        this.consumeSettingsNavRequest();
      }
    };
  }

  private async handleUpdateSettings(next: UserSettings): Promise<void> {
    try {
      await this.settingsStore.save(next);
    } catch (_) {
      this.patchSnapshot({ statusBannerText: AppStrings.get('storage_credential_save_failed') });
      return;
    }
    this.patchSnapshot({ settings: next });
    this.httpClient.configureEndpoint(next.serverUrl, next.allowHttpCleartext);
    this.assistantSession.setChatMode(next.aiChatMode);
    this.syncSecretAndEngineSettings(next);
    this.applySettingsSideEffects(next);
  }

  private async fetchAiModels(endpoint: string, apiKey: string): Promise<string[]> {
    const cleanEp: string = endpoint.trim();
    if (cleanEp.length === 0) {
      return ['gpt-4o-mini'];
    }
    const s: UserSettings = this.snapshot.settings;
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
    } catch (_err) {
    }
    return ['gpt-4o-mini'];
  }

  private bindCallDeclineReceiver(): void {
    this.callNotification.unregisterDeclineReceiver();
    this.callNotification.registerDeclineReceiver((callId: string) => {
      this.declineIncomingCall(callId).catch(() => {});
    });
  }

  private async handlePushWakeSignal(signal: PushWakeSignal): Promise<void> {
    if (isPushWakeSignalExpired(signal)) {
      return;
    }
    const nowMs: number = Date.now();
    const sigKey: string = `${signal.type}|${signal.callId}|${signal.expiresAtMs}`;
    if (sigKey === this.lastPushWakeSignature && nowMs - this.lastPushWakeAtMs < 2500) {
      return;
    }
    this.lastPushWakeSignature = sigKey;
    this.lastPushWakeAtMs = nowMs;

    if (
      signal.type === PUSH_WAKE_TYPE_CALL_CANCELLED ||
      signal.type === PUSH_WAKE_TYPE_CALL_TIMEOUT ||
      signal.type === PUSH_WAKE_TYPE_CALL_ENDED
    ) {
      const targetCallId: string = signal.callId.trim();
      const curBanner: IncomingCallBannerState | null = this.snapshot.incomingBanner;
      const curSession: CallSession | null = this.snapshot.callSession;
      const clearBanner: boolean =
        curBanner !== null && (targetCallId.length === 0 || curBanner.callId === targetCallId);
      const clearCallSess: boolean =
        curSession !== null &&
        curSession.phase !== CallPhase.CONNECTED &&
        (targetCallId.length === 0 || curSession.callId === targetCallId);
      const endId: string = targetCallId.length > 0
        ? targetCallId
        : (curBanner !== null ? curBanner.callId : (curSession !== null ? curSession.callId : ''));

      await this.ringtonePlayer.stop();
      await this.callNotification.cancel();
      if (endId.length > 0) {
        if (this.systemVoipUiCallId === endId) {
          this.systemVoipUiCallId = '';
        }
        PushRegistrationStore.reportCallState(
          endId,
          voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
        ).catch(() => {});
        PushRegistrationStore.clearReportedIncomingCall(endId);
        if (this.callCoordinator !== null) {
          try {
            const endEvt: Record<string, Object> = {};
            endEvt['type'] = signal.type;
            endEvt['callID'] = endId;
            this.callCoordinator.reduceJson(JSON.stringify(endEvt), Date.now());
          } catch (_cErr) {}
        }
      }
      if (clearCallSess) {
        this.activeCallId = '';
        this.lastReportedCallActiveId = '';
        this.lastReportedCallAudioMicOn = null;
        this.lastReportedCallAudioSpeakerOn = null;
        this.networkBoost.deactivate();
        this.meetingEngine.leaveMeeting('remote_ended').catch(() => {});
      }
      if (clearBanner || clearCallSess) {
        this.patchSnapshot({
          incomingBanner: clearBanner ? null : this.snapshot.incomingBanner,
          callSession: clearCallSess ? null : this.snapshot.callSession
        });
        this.syncMeetingAndCallPlatformState();
      }
      return;
    }

    if (signal.type === PUSH_WAKE_TYPE_CALL_INCOMING) {
      if (this.snapshot.session === null) {
        try {
          const prefs: LoginPrefs = this.credentialStore.getLoginPrefs();
          const bioProtected: boolean = this.credentialStore.isBiometricProtected();
          const hasSaved: boolean = !bioProtected && await this.credentialStore.hasSavedSessionAvailable();
          if (prefs.rememberAccount && prefs.autoLogin && hasSaved) {
            await this.resumeSavedSession();
          }
        } catch (_resErr) {}
      }
      this.httpClient.evictIdleConnections();
      const s: AuthSession | null = this.snapshot.session;
      if (s !== null && s.imToken.length > 0) {
        this.eventStream.reconnectNow(true);
        await this.checkActiveIncomingCall();
      }
    }
  }

  private presentIncomingCallInvite(inv: CallInviteMessage, rawJson: string = ''): void {
    let rawIsMeetingInvite: boolean = inv.isMeetingInvite === true;
    let rawMeetingTitle: string = inv.meetingTitle !== undefined ? inv.meetingTitle : '';
    let rawE2eeReq: boolean = inv.e2eeRequired;

    let coordJson: string = '';
    const parsedRaw: Record<string, Object> | null = rawJson.length > 0 ? JsonFieldReader.parseRecord(rawJson) : null;
    if (parsedRaw !== null) {
      const sessObj: Record<string, Object> = JsonFieldReader.obj(parsedRaw, 'session') ?? parsedRaw;
      const mode: string = JsonFieldReader.str(sessObj, 'mode', JsonFieldReader.str(parsedRaw, 'mode')).trim().toLowerCase();
      if (mode === 'meeting_invite' || JsonFieldReader.bool(sessObj, 'isMeetingInvite', false)) {
        rawIsMeetingInvite = true;
      }
      if (rawMeetingTitle.length === 0) {
        rawMeetingTitle = JsonFieldReader.str(
          sessObj,
          'meetingTitle',
          JsonFieldReader.str(parsedRaw, 'meetingTitle', JsonFieldReader.str(sessObj, 'title'))
        );
      }
      if (!rawE2eeReq && JsonFieldReader.bool(sessObj, 'e2eeRequired', false)) {
        rawE2eeReq = true;
      }
      parsedRaw['localInMeeting'] = this.snapshot.inMeeting;
      coordJson = JSON.stringify(parsedRaw);
    } else if (inv.callId.length > 0) {
      const fallbackEvt: Record<string, Object> = {};
      fallbackEvt['type'] = 'call.incoming';
      fallbackEvt['callID'] = inv.callId;
      fallbackEvt['callerUserID'] = inv.callerUserId;
      fallbackEvt['callerNickname'] = inv.callerNickname;
      fallbackEvt['mediaType'] = inv.callType === CallType.AUDIO ? 'audio' : 'video';
      fallbackEvt['mode'] = rawIsMeetingInvite ? 'meeting_invite' : 'direct';
      fallbackEvt['meetingTitle'] = rawMeetingTitle;
      fallbackEvt['e2eeRequired'] = rawE2eeReq;
      fallbackEvt['localInMeeting'] = this.snapshot.inMeeting;
      coordJson = JSON.stringify(fallbackEvt);
    }

    if (this.callCoordinator !== null && coordJson.length > 0) {
      try {
        const coordSnap: NativeCallInviteSnapshot = this.callCoordinator.reduceJson(coordJson, Date.now());
        const transStr: string = coordSnap.stateJson;
        const trans: Record<string, Object> | null = JsonFieldReader.parseRecord(transStr);
        if (trans !== null) {
          const rejectCallId: string = JsonFieldReader.str(trans, 'sendRejectCallId').trim();
          if (rejectCallId.length > 0) {
            const rejectReason: string = JsonFieldReader.str(trans, 'sendRejectReason', 'busy');
            const rejBody: Record<string, Object> = {};
            rejBody['callID'] = rejectCallId;
            rejBody['reason'] = rejectReason;
            this.httpClient.postJson<boolean>(
              OpenMeetingEndpoints.CALL_REJECT,
              rejBody,
              (_r: Record<string, Object>) => true
            ).catch(() => {});
            return;
          }
        }
      } catch (_cErr) {}
    }

    if (this.snapshot.callSession !== null && this.snapshot.callSession.callId === inv.callId) {
      return;
    }

    const prev: IncomingCallBannerState | null = this.snapshot.incomingBanner;
    const isSamePrev: boolean = prev !== null && prev.callId === inv.callId;
    const incomingHasRealCallerId: boolean = inv.callerUserId.trim().length > 0 && inv.callerUserId !== 'caller';
    const incomingHasRealName: boolean = inv.callerNickname.trim().length > 0 && inv.callerNickname !== 'Incoming Call';

    const resolvedCallerId: string = incomingHasRealCallerId
      ? inv.callerUserId.trim()
      : (isSamePrev && prev !== null && prev.callerUserId.length > 0 ? prev.callerUserId : inv.callerUserId);
    const resolvedCallerName: string = incomingHasRealName
      ? inv.callerNickname.trim()
      : (isSamePrev && prev !== null && prev.callerName.length > 0 && prev.callerName !== 'Incoming Call'
          ? prev.callerName
          : (resolvedCallerId.length > 0 ? resolvedCallerId : 'Incoming Call'));
    const resolvedFaceUrl: string = inv.callerFaceUrl.length > 0
      ? inv.callerFaceUrl
      : (isSamePrev && prev !== null ? prev.callerFaceUrl : '');
    const resolvedMeetingInvite: boolean =
      rawIsMeetingInvite || (isSamePrev && prev !== null && prev.isMeetingInvite === true);
    const resolvedMeetingTitle: string = rawMeetingTitle.length > 0
      ? rawMeetingTitle
      : (isSamePrev && prev !== null && prev.meetingTitle !== undefined ? prev.meetingTitle : '');
    const resolvedE2ee: boolean =
      rawE2eeReq || (isSamePrev && prev !== null && (prev.e2eeEnabled === true || prev.e2eeRequired === true));

    if (
      isSamePrev &&
      prev !== null &&
      prev.callerUserId === resolvedCallerId &&
      prev.callerName === resolvedCallerName &&
      prev.callerFaceUrl === resolvedFaceUrl &&
      prev.callType === inv.callType &&
      prev.isMeetingInvite === resolvedMeetingInvite &&
      (prev.meetingTitle ?? '') === resolvedMeetingTitle &&
      (prev.e2eeRequired ?? false) === resolvedE2ee
    ) {
      return;
    }

    const banner: IncomingCallBannerState = {
      visible: true,
      callId: inv.callId,
      callerUserId: resolvedCallerId,
      callerName: resolvedCallerName,
      callerFaceUrl: resolvedFaceUrl,
      callType: inv.callType,
      receivedAtMs: isSamePrev && prev !== null ? prev.receivedAtMs : Date.now(),
      isMeetingInvite: resolvedMeetingInvite,
      meetingTitle: resolvedMeetingTitle,
      e2eeEnabled: resolvedE2ee,
      e2eeRequired: resolvedE2ee
    };
    this.patchSnapshot({ incomingBanner: banner });
    this.syncMeetingAndCallPlatformState();
  }

  private async checkActiveIncomingCall(): Promise<void> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null || session.imToken.length === 0) {
      return;
    }
    const rev: number = this.authRevision;
    const body: Record<string, Object> = {};
    const res = await this.httpClient.postJson<CallInviteMessage | null>(
      OpenMeetingEndpoints.CALL_ACTIVE,
      body,
      (rec: Record<string, Object>): CallInviteMessage | null => {
        const parsed: CallInviteMessage | null = OpenMeetingJsonParsers.parseActiveCallSession(rec);
        if (parsed === null) {
          return null;
        }
        const sessObj: Record<string, Object> = JsonFieldReader.obj(rec, 'session') ?? rec;
        const mode: string = JsonFieldReader.str(sessObj, 'mode', JsonFieldReader.str(rec, 'mode')).trim().toLowerCase();
        const mTitle: string = JsonFieldReader.str(
          sessObj,
          'meetingTitle',
          JsonFieldReader.str(rec, 'meetingTitle', JsonFieldReader.str(sessObj, 'title'))
        );
        return {
          callId: parsed.callId,
          roomName: parsed.roomName,
          livekitUrl: parsed.livekitUrl,
          livekitToken: parsed.livekitToken,
          e2eeRequired: parsed.e2eeRequired,
          callerUserId: parsed.callerUserId,
          callerNickname: parsed.callerNickname,
          callerFaceUrl: parsed.callerFaceUrl,
          calleeUserId: parsed.calleeUserId,
          calleeNickname: parsed.calleeNickname,
          callType: parsed.callType,
          createdAtMs: parsed.createdAtMs,
          timeoutSeconds: parsed.timeoutSeconds,
          endReason: parsed.endReason,
          isMeetingInvite: parsed.isMeetingInvite === true || mode === 'meeting_invite' || JsonFieldReader.bool(sessObj, 'isMeetingInvite', false),
          meetingTitle: parsed.meetingTitle !== undefined && parsed.meetingTitle.length > 0 ? parsed.meetingTitle : mTitle
        };
      }
    );
    if (rev !== this.authRevision || !res.ok) {
      return;
    }
    if (res.data === null) {
      const cur: IncomingCallBannerState | null = this.snapshot.incomingBanner;
      if (
        cur !== null &&
        cur.callerUserId !== 'debug_caller' &&
        !cur.callId.startsWith('debug') &&
        (this.snapshot.callSession === null || this.snapshot.callSession.callId !== cur.callId)
      ) {
        if (this.systemVoipUiCallId === cur.callId) {
          this.systemVoipUiCallId = '';
        }
        PushRegistrationStore.reportCallState(
          cur.callId,
          voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED
        ).catch(() => {});
        PushRegistrationStore.clearReportedIncomingCall(cur.callId);
        this.patchSnapshot({ incomingBanner: null });
        this.syncMeetingAndCallPlatformState();
      }
      return;
    }
    this.presentIncomingCallInvite(res.data);
  }

  public async removeMeetingParticipant(targetUserId: string): Promise<void> {
    const session: AuthSession | null = this.snapshot.session;
    const meetingId: string = this.snapshot.meetingState.meetingId;
    const cleanTarget: string = targetUserId.trim();
    if (session === null || session.imToken.length === 0 || meetingId.length === 0 || cleanTarget.length === 0) {
      return;
    }
    const body: Record<string, Object> = {};
    body['meetingID'] = meetingId;
    body['userID'] = session.userId;
    body['participantUserIDs'] = [cleanTarget];
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.REMOVE_PARTICIPANTS,
      body,
      (_r: Record<string, Object>) => true
    );
  }

  public async transferMeetingHost(targetUserId: string): Promise<void> {
    const session: AuthSession | null = this.snapshot.session;
    const meetingId: string = this.snapshot.meetingState.meetingId;
    const cleanTarget: string = targetUserId.trim();
    if (session === null || session.imToken.length === 0 || meetingId.length === 0 || cleanTarget.length === 0) {
      return;
    }
    const body: Record<string, Object> = {};
    body['meetingID'] = meetingId;
    body['userID'] = session.userId;
    body['hostUserID'] = cleanTarget;
    body['coHostUserIDs'] = [];
    const res = await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.SET_MEETING_HOST,
      body,
      (_r: Record<string, Object>) => true
    );
    if (res.ok) {
      await this.refreshProfileAndCatalog(this.authRevision);
    }
  }

  public getRemoteControlState(): RemoteControlSessionState {
    return this.meetingEngine.getRemoteControlState();
  }

  public requestRemoteControl(): void {
    this.meetingEngine.requestRemoteControl();
  }

  public releaseRemoteControl(): void {
    this.meetingEngine.releaseRemoteControl();
  }

  public sendRemoteControlPayload(payload: ArrayBuffer): void {
    this.meetingEngine.sendRemoteControlPayload(payload);
  }

  public async checkForUpdates(): Promise<void> {
    await this.updateController.checkForUpdate(
      this.snapshot.settings.serverUrl,
      this.runtimeVersionCode,
      DEFAULT_UPDATE_PUBKEY_HEX,
      this.context,
      this.snapshot.settings.allowHttpCleartext
    );
  }

  public dismissUpdateDialog(): void {
    this.updateController.dismiss();
  }

  public async triggerUpdateAction(): Promise<void> {
    await this.updateController.triggerDownloadOrOpen(this.context);
  }

  public cancelUpdateDownload(): void {
    this.updateController.cancelDownload();
  }

  public async startLocalScreenShare(nextOpts: ShareProtectionOptions): Promise<MediaIntentOutcome> {
    this.updateShareOptions(nextOpts);
    this.meetingEngine.setShareExcludeWindowIds(this.shareFloatingController.getSubWindowIds());
    return this.meetingEngine.toggleScreenShare(
      true,
      resolveSharePresetOptions(
        nextOpts.highClarity,
        nextOpts.captureSystemAudio,
        nextOpts.privacyMode
      )
    );
  }

  public switchShareSource(): boolean {
    return this.meetingEngine.presentSharePicker();
  }

  public toggleScreenSharePaused(): boolean {
    const paused: boolean = this.meetingEngine.toggleScreenSharePaused();
    this.shareFloatingController.updateState(
      paused,
      Math.floor(this.lastShareElapsedMs / 1000),
      this.snapshot.meetingState.screenShareCapturedContentVisible
    );
    return paused;
  }

  public updateShareFloatingState(elapsedMs: number): void {
    this.lastShareElapsedMs = Math.max(0, elapsedMs);
    this.shareFloatingController.updateState(
      this.meetingEngine.isScreenSharePaused(),
      Math.floor(this.lastShareElapsedMs / 1000),
      this.snapshot.meetingState.screenShareCapturedContentVisible
    );
    this.shareFloatingController
      .syncBackgroundNotification(
        this.snapshot.meetingState.screenShareEnabled,
        this.appInForeground,
        this.snapshot.shareOptions.captureSystemAudio
      )
      .catch(() => {});
  }

  private exportRedactedDiagnostics(): void {
    const crashRecords = new CrashEvidenceStore(this.context).loadRecent();
    const report: string = DiagnosticsSupport.buildRedactedReport(
      this.snapshot.settings.serverUrl,
      this.snapshot.meetingState.meetingId,
      this.meetingEngine.getLatestQos(),
      crashRecords
    );
    this.patchSnapshot({
      statusBannerText: `${report.length} bytes diagnostics ready`
    });
  }

  // --- Platform Sync (Notification, Ringtone, Orientation, KeepScreenOn, Privacy, PiP) ---

  private async syncIncomingCallUiAsync(
    incoming: IncomingCallBannerState | null,
    outgoingRinging: boolean,
    suppressedByShare: boolean
  ): Promise<void> {
    if (suppressedByShare) {
      await this.callNotification.cancel();
      await this.ringtonePlayer.stop();
      return;
    }

    if (incoming !== null && incoming.visible && incoming.callId.length > 0) {
      const targetCallId: string = incoming.callId;
      if (!this.appInForeground) {
        const reportedBySystem: boolean = await PushRegistrationStore.reportSystemIncomingCall(
          targetCallId,
          incoming.callerName,
          incoming.callType === CallType.VIDEO
        );
        const latest: SessionUiSnapshot = this.snapshot;
        if (
          latest.incomingBanner === null ||
          !latest.incomingBanner.visible ||
          latest.incomingBanner.callId !== targetCallId
        ) {
          return;
        }
        if (reportedBySystem) {
          this.systemVoipUiCallId = targetCallId;
          await this.callNotification.cancel();
          await this.ringtonePlayer.stop();
          return;
        }
        this.systemVoipUiCallId = '';
        await this.callNotification.syncNotification(latest.incomingBanner, this.appInForeground, suppressedByShare);
        await this.ringtonePlayer.start();
        return;
      }

      await this.callNotification.cancel();
      if (this.systemVoipUiCallId === targetCallId) {
        await this.ringtonePlayer.stop();
      } else {
        await this.ringtonePlayer.start();
      }
      return;
    }

    this.systemVoipUiCallId = '';
    PushRegistrationStore.clearReportedIncomingCall('');
    await this.callNotification.cancel();
    if (outgoingRinging) {
      await this.ringtonePlayer.start();
    } else {
      await this.ringtonePlayer.stop();
    }
  }

  private syncMeetingAndCallPlatformState(): void {
    const s: SessionUiSnapshot = this.snapshot;
    const shareActive: boolean = s.meetingState.screenShareEnabled || s.meetingState.activeShareParticipantId.length > 0;
    const suppressedByShare: boolean = s.meetingState.screenShareEnabled && s.shareOptions.callProtection;

    // 1. Incoming Call VoIP Kit vs Local Notification & Ringtone Mutual Exclusion
    const outgoingRinging: boolean =
      s.callSession !== null && s.callSession.phase === CallPhase.OUTGOING_RINGING;
    this.syncIncomingCallUiAsync(s.incomingBanner, outgoingRinging, suppressedByShare).catch(() => {});

    // 2. KeepScreenOn & Privacy Window Shield
    const keepScreenOn: boolean =
      (s.inMeeting && s.settings.keepScreenOnInMeeting) ||
      (s.callSession !== null && s.callSession.phase === CallPhase.CONNECTED);
    EntryRuntimeBridge.setKeepScreenOn(keepScreenOn);
    EntryRuntimeBridge.setPrivacyMode(s.meetingState.screenShareEnabled && s.shareOptions.privacyMode);

    // 3. Orientation Policy & Landscape System Bar Hiding
    const targetOrient: MeetingWindowOrientationMode = MeetingOrientationPolicy.resolveOrientation(
      s.inMeeting,
      shareActive,
      s.landscapeShareRequested
    );
    EntryRuntimeBridge.applyOrientationMode(targetOrient);
    EntryRuntimeBridge.setSystemBarVisible(
      targetOrient !== MeetingWindowOrientationMode.LANDSCAPE_IMMERSIVE
    );

    // 4. Status Bar Contrast
    const palette = CohavoraTheme.currentPalette();
    EntryRuntimeBridge.updateSystemBarAppearance(s.inMeeting || palette.isDark);

    // 5. ContinuousTask / AVSession / NetworkBoost / Plan A PiP Policy
    const directCallConnected: boolean =
      s.callSession !== null && s.callSession.phase === CallPhase.CONNECTED;
    if (s.inMeeting && s.meetingState.connected) {
      const micMuted: boolean = !s.meetingState.micEnabled;
      const isVideoMode: boolean =
        s.meetingState.cameraEnabled || s.meetingState.screenShareEnabled || shareActive;
      if (this.lastMicTaskMuted !== micMuted) {
        this.lastMicTaskMuted = micMuted;
        this.continuousTask.setMicrophoneMuted(micMuted).catch(() => {});
      }
      if (this.lastShareTaskActive !== s.meetingState.screenShareEnabled) {
        this.lastShareTaskActive = s.meetingState.screenShareEnabled;
        this.continuousTask.setScreenShareTaskActive(s.meetingState.screenShareEnabled).catch(() => {});
      }
      this.continuousTask.updateMetadata(
        s.meetingState.title.length > 0 ? s.meetingState.title : s.meetingState.meetingId,
        `${s.meetingState.participants.length} participants`,
        s.meetingState.micEnabled,
        isVideoMode
      ).catch(() => {});
      this.networkBoost.updateMode(isVideoMode);
      this.pipAndSubWindow.ensurePipConfigured(
        true,
        true,
        s.meetingState.screenShareEnabled,
        s.meetingState.activeShareParticipantId.length > 0,
        micMuted,
        false,
        s.meetingState.cameraEnabled
      );
    } else if (directCallConnected && s.callSession !== null) {
      const micMuted: boolean = !s.callMicOn;
      const isVideoCall: boolean = s.callSession.callType === CallType.VIDEO || s.callCamOn;
      if (this.lastMicTaskMuted !== micMuted) {
        this.lastMicTaskMuted = micMuted;
        this.continuousTask.setMicrophoneMuted(micMuted).catch(() => {});
      }
      if (this.lastShareTaskActive) {
        this.lastShareTaskActive = false;
        this.continuousTask.setScreenShareTaskActive(false).catch(() => {});
      }
      this.continuousTask.updateMetadata(
        s.callSession.peerNickname.length > 0 ? s.callSession.peerNickname : s.callSession.peerUserId,
        isVideoCall ? 'Video Call' : 'Audio Call',
        s.callMicOn,
        isVideoCall
      ).catch(() => {});
      this.networkBoost.updateMode(isVideoCall);
      if (isVideoCall) {
        this.pipAndSubWindow.ensurePipConfigured(
          true,
          true,
          false,
          false,
          micMuted,
          true,
          s.callCamOn
        );
      } else {
        this.pipAndSubWindow.stopPip();
      }
    } else {
      if (this.lastShareTaskActive) {
        this.lastShareTaskActive = false;
        this.continuousTask.setScreenShareTaskActive(false).catch(() => {});
      }
      this.pipAndSubWindow.stopPip();
    }

    // 6. Adaptive Screen-Share Floating Bar & Background Notification (Decision D1)
    this.shareFloatingController
      .syncVisibility(
        s.meetingState.screenShareEnabled && s.shareOptions.floatingBar,
        EntryRuntimeBridge.getWindowStage()
      )
      .then(() => {
        if (this.snapshot.meetingState.screenShareEnabled) {
          this.meetingEngine.setShareExcludeWindowIds(this.shareFloatingController.getSubWindowIds());
        }
      })
      .catch(() => {});
    this.shareFloatingController
      .syncBackgroundNotification(
        s.meetingState.screenShareEnabled,
        this.appInForeground,
        s.shareOptions.captureSystemAudio
      )
      .catch(() => {});
  }

  // --- SubWindow Annotation Launcher ---

  public async openSubWindowAnnotation(): Promise<void> {
    const stage: window.WindowStage | null = EntryRuntimeBridge.getWindowStage();
    const opened: boolean = await this.pipAndSubWindow.openSubWindowAnnotation(stage);
    if (!opened) {
      this.openSecondaryRoute(AppSecondaryRoute.ANNOTATION);
    }
  }

  // --- AutomationWS Loopback Host ---

  public startAutomationWs(port: number, secret: string, readyFilePath: string = ''): boolean {
    return this.automationHost.start(port, secret, {
      executeCommand: async (method: string, paramsJson: string): Promise<string> => {
        return this.executeAutomationCommand(method, paramsJson);
      }
    }, readyFilePath);
  }

  private buildPreferencesJson(): Record<string, Object> {
    const s: UserSettings = this.snapshot.settings;
    const res: Record<string, Object> = {};
    res['enableMicrophoneOnJoin'] = s.defaultMicOn;
    res['enableCameraOnJoin'] = s.defaultCameraOn;
    res['allMeetingsE2ee'] = s.e2eeEnabled;
    res['e2eeDefault'] = s.e2eeEnabled;
    res['trustUserCa'] = s.trustUserCa;
    res['theme'] = s.appearanceMode;
    res['appLanguage'] = s.appLanguage;
    res['videoQuality'] = s.videoQuality;
    res['videoEncoderMode'] = s.videoEncoderMode;
    res['videoCodecPreference'] = s.videoCodecPreference;
    res['highClarityShare'] = this.snapshot.shareOptions.highClarity;
    return res;
  }

  private async executeAutomationCommand(method: string, paramsJson: string): Promise<string> {
    const args: Record<string, Object> = JsonFieldReader.parseRecord(paramsJson) ?? {};
    const out: Record<string, Object> = {};

    if (method === 'ping' || method === 'PingUiThread') {
      out['pong'] = true;
      out['uiThreadAlive'] = true;
      out['appInForeground'] = this.appInForeground;
      out['hasActiveMeeting'] = this.snapshot.inMeeting;
      return JSON.stringify(out);
    }
    if (method === 'GetVersion') {
      out['appName'] = 'Cohavora';
      out['appVersion'] = this.runtimeVersionName;
      out['versionCode'] = this.runtimeVersionCode;
      out['rpcVersion'] = 1;
      out['platform'] = 'harmonyos';
      return JSON.stringify(out);
    }
    if (method === 'GetProcessDiagnostics') {
      const m: MeetingUiState = this.meetingEngine.getState();
      out['platform'] = 'harmonyos';
      out['appInForeground'] = this.appInForeground;
      out['inMeeting'] = this.snapshot.inMeeting;
      out['connected'] = m.connected;
      out['reconnecting'] = m.reconnecting;
      out['roomHandle'] = this.meetingEngine.getRoomHandle();
      out['wsRunning'] = this.automationHost.isRunning();
      return JSON.stringify(out);
    }
    if (method === 'ExportDiagnosticsBundle') {
      const crashRecords = new CrashEvidenceStore(this.context).loadRecent();
      const report: string = DiagnosticsSupport.buildRedactedReport(
        this.snapshot.settings.serverUrl,
        this.snapshot.meetingState.meetingId,
        this.meetingEngine.getLatestQos(),
        crashRecords
      );
      const fileName: string = `cohavora_ohos_diag_${Date.now()}.txt`;
      const reportPath: string = `${this.context.cacheDir}/${fileName}`;
      const bytes: Uint8Array = new util.TextEncoder('utf-8').encodeInto(report);
      const file: fs.File = fs.openSync(
        reportPath,
        fs.OpenMode.CREATE | fs.OpenMode.WRITE_ONLY | fs.OpenMode.TRUNC
      );
      try {
        const ab: ArrayBuffer = new ArrayBuffer(bytes.byteLength);
        new Uint8Array(ab).set(bytes);
        fs.writeSync(file.fd, ab);
      } finally {
        fs.closeSync(file);
      }
      out['ok'] = true;
      out['reportPath'] = reportPath;
      out['fileName'] = fileName;
      out['sizeBytes'] = bytes.byteLength;
      return JSON.stringify(out);
    }
    if (method === 'GetAuthState') {
      out['loggedIn'] = this.snapshot.session !== null;
      out['userId'] = this.snapshot.session !== null ? this.snapshot.session.userId : '';
      out['nickname'] = this.snapshot.session !== null ? this.snapshot.session.nickname : '';
      out['authBusy'] = this.snapshot.authBusy;
      return JSON.stringify(out);
    }
    if (method === 'GetClientPreferences') {
      return JSON.stringify(this.buildPreferencesJson());
    }
    if (method === 'SetClientPreferences') {
      const next: UserSettings = copyUserSettings(this.snapshot.settings);
      if (args['enableMicrophoneOnJoin'] !== undefined) {
        next.defaultMicOn = JsonFieldReader.bool(args, 'enableMicrophoneOnJoin', next.defaultMicOn);
      }
      if (args['enableCameraOnJoin'] !== undefined) {
        next.defaultCameraOn = JsonFieldReader.bool(args, 'enableCameraOnJoin', next.defaultCameraOn);
      }
      if (args['allMeetingsE2ee'] !== undefined || args['e2eeDefault'] !== undefined) {
        const rawFlag: boolean = JsonFieldReader.bool(
          args,
          'allMeetingsE2ee',
          JsonFieldReader.bool(args, 'e2eeDefault', next.e2eeEnabled)
        );
        next.e2eeEnabled = rawFlag;
      }
      if (args['trustUserCa'] !== undefined) {
        next.trustUserCa = JsonFieldReader.bool(args, 'trustUserCa', next.trustUserCa);
      }
      await this.handleUpdateSettings(next);
      return JSON.stringify(this.buildPreferencesJson());
    }
    if (method === 'get_state' || method === 'GetSessionState') {
      out['loggedIn'] = this.snapshot.session !== null;
      out['userId'] = this.snapshot.session !== null ? this.snapshot.session.userId : '';
      out['activeTab'] = this.snapshot.activeTab;
      out['activeRoute'] = this.snapshot.activeRoute;
      const liveMeeting: MeetingUiState = this.meetingEngine.getState();
      out['inMeeting'] = this.snapshot.inMeeting;
      out['hasActiveRoom'] = this.snapshot.inMeeting && liveMeeting.meetingId.length > 0;
      out['pipActive'] = this.snapshot.pipActive;
      out['meetingConnected'] = liveMeeting.connected;
      out['isMeetingReady'] = liveMeeting.connected;
      out['isHost'] = liveMeeting.localRole === ParticipantRole.HOST;
      out['meetingId'] = liveMeeting.meetingId;
      out['meetingCode'] = liveMeeting.meetingNumber;
      out['meetingNumber'] = liveMeeting.meetingNumber;
      out['e2eeEnabled'] = liveMeeting.e2eeEnabled;
      out['e2eeStatusText'] = liveMeeting.e2eeStatusText;
      out['screenShareEnabled'] = liveMeeting.screenShareEnabled;
      out['micEnabled'] = liveMeeting.micEnabled;
      out['localAudioMuted'] = !liveMeeting.micEnabled;
      out['cameraEnabled'] = liveMeeting.cameraEnabled;
      out['localVideoEnabled'] = liveMeeting.cameraEnabled;
      out['participantCount'] = liveMeeting.participants.length;
      out['chatCount'] = liveMeeting.chatMessages.length;
      out['upcomingCount'] = this.snapshot.catalog.upcomingMeetings.length;
      out['latestUpcomingId'] = this.snapshot.catalog.upcomingMeetings.length > 0
        ? this.snapshot.catalog.upcomingMeetings[0].meetingId
        : '';
      out['friendCount'] = this.snapshot.directory.friends.length;
      out['language'] = AppStrings.currentLanguageCode();
      out['callPhase'] = this.snapshot.callSession !== null ? this.snapshot.callSession.phase : 'idle';
      out['incomingCallId'] = this.snapshot.incomingBanner !== null ? this.snapshot.incomingBanner.callId : '';
      try {
        const caps: KernelCapabilitySummary = KernelInfoProvider.getCapabilitiesSummary();
        out['abiVersion'] = caps.abiVersion;
        out['businessAbiVersion'] = caps.businessAbiVersion;
        out['e2eeBackendAvailable'] = caps.e2eeBackendAvailable;
        out['avcodecOhosAvailable'] = caps.avcodecOhosAvailable;
        out['activeVideoCodec'] = caps.activeVideoCodec;
      } catch (_capErr) {
        out['abiVersion'] = 0;
        out['businessAbiVersion'] = 0;
        out['e2eeBackendAvailable'] = false;
      }
      out['statusBannerText'] = this.snapshot.statusBannerText;
      return JSON.stringify(out);
    }
    if (method === 'login' || method === 'Login') {
      const acct: string = JsonFieldReader.str(args, 'account', JsonFieldReader.str(args, 'username'));
      const srv: string = JsonFieldReader.str(
        args,
        'serverUrl',
        JsonFieldReader.str(args, 'serviceUrl', this.snapshot.settings.serverUrl)
      );
      const allowHttp: boolean = JsonFieldReader.bool(
        args,
        'allowHttp',
        JsonFieldReader.bool(args, 'allowInsecureHttp', this.snapshot.settings.allowHttpCleartext)
      );
      const ok: boolean = await this.login(
        acct,
        JsonFieldReader.str(args, 'password'),
        srv,
        JsonFieldReader.str(args, 'regUrl', this.snapshot.regUrl),
        allowHttp
      );
      out['ok'] = ok;
      out['userId'] = this.snapshot.session !== null ? this.snapshot.session.userId : '';
      out['nickname'] = this.snapshot.session !== null ? this.snapshot.session.nickname : '';
      out['authError'] = this.snapshot.authError;
      return JSON.stringify(out);
    }
    if (method === 'logout' || method === 'Logout') {
      const wasLoggedIn: boolean = this.snapshot.session !== null;
      await this.performLogout('');
      out['ok'] = true;
      out['wasLoggedIn'] = wasLoggedIn;
      return JSON.stringify(out);
    }
    if (method === 'book_meeting' || method === 'BookMeeting') {
      const delayMin: number = Math.max(1, JsonFieldReader.num(args, 'delayMinutes', 5));
      const startMs: number = JsonFieldReader.num(args, 'startTimeMs', Date.now() + delayMin * 60 * 1000);
      await this.bookMeeting(
        JsonFieldReader.str(args, 'title', 'Cohavora Scheduled Meeting'),
        startMs,
        JsonFieldReader.num(args, 'durationMin', JsonFieldReader.num(args, 'durationMinutes', 30)),
        JsonFieldReader.str(args, 'password'),
        JsonFieldReader.bool(args, 'e2eeEnabled', JsonFieldReader.bool(args, 'e2eeRequired', false))
      );
      out['ok'] = true;
      out['upcomingCount'] = this.snapshot.catalog.upcomingMeetings.length;
      const latest: ScheduledMeetingItem | null = this.snapshot.catalog.upcomingMeetings.length > 0
        ? this.snapshot.catalog.upcomingMeetings[0]
        : null;
      out['latestUpcomingId'] = latest !== null ? latest.meetingId : '';
      out['meetingId'] = latest !== null ? latest.meetingId : '';
      out['meetingCode'] = latest !== null ? latest.meetingNumber : '';
      out['title'] = latest !== null ? latest.title : '';
      return JSON.stringify(out);
    }
    if (method === 'cancel_meeting') {
      await this.cancelScheduledMeeting(JsonFieldReader.str(args, 'meetingId'));
      out['ok'] = true;
      out['upcomingCount'] = this.snapshot.catalog.upcomingMeetings.length;
      return JSON.stringify(out);
    }
    if (method === 'refresh_catalog') {
      await this.refreshProfileAndCatalog(this.authRevision);
      out['ok'] = true;
      out['upcomingCount'] = this.snapshot.catalog.upcomingMeetings.length;
      return JSON.stringify(out);
    }
    if (method === 'refresh_contacts') {
      await this.refreshContactsAndOrg(this.authRevision);
      out['ok'] = true;
      out['friendCount'] = this.snapshot.directory.friends.length;
      return JSON.stringify(out);
    }
    if (method === 'start_quick_meeting' || method === 'StartQuickMeeting') {
      const ok: boolean = await this.createImmediateMeeting(JsonFieldReader.str(args, 'e2eeKey'));
      out['ok'] = ok;
      out['meetingId'] = this.snapshot.meetingState.meetingId;
      out['meetingNumber'] = this.snapshot.meetingState.meetingNumber;
      return JSON.stringify(out);
    }
    if (method === 'join_meeting' || method === 'JoinMeeting') {
      const mid: string = JsonFieldReader.str(args, 'meetingId', JsonFieldReader.str(args, 'meeting_id'));
      const e2eeOn: boolean = JsonFieldReader.bool(
        args,
        'e2eeEnabled',
        JsonFieldReader.bool(args, 'e2eeRequired', JsonFieldReader.bool(args, 'enableE2ee', false))
      );
      const ok: boolean = await this.joinMeeting(
        mid,
        JsonFieldReader.str(args, 'password'),
        JsonFieldReader.bool(args, 'micOn', this.snapshot.settings.defaultMicOn),
        JsonFieldReader.bool(args, 'camOn', this.snapshot.settings.defaultCameraOn),
        e2eeOn,
        JsonFieldReader.str(args, 'e2eeKey')
      );
      out['ok'] = ok;
      out['meetingId'] = this.snapshot.meetingState.meetingId;
      return JSON.stringify(out);
    }
    if (method === 'leave_meeting' || method === 'LeaveMeeting') {
      const endAll: boolean = JsonFieldReader.bool(args, 'endAll', false);
      await this.leaveOrEndMeeting(endAll);
      out['ok'] = true;
      out['endedForAll'] = endAll;
      return JSON.stringify(out);
    }
    if (method === 'EndMeeting') {
      await this.leaveOrEndMeeting(true);
      out['ok'] = true;
      out['endedForAll'] = true;
      return JSON.stringify(out);
    }
    if (method === 'navigate_tab') {
      this.selectTab(JsonFieldReader.str(args, 'tab', 'home'));
      out['ok'] = true;
      return JSON.stringify(out);
    }
    if (method === 'set_language') {
      const langParam: string = JsonFieldReader.str(args, 'lang', 'system');
      let nextLang: AppLanguage = AppLanguage.SYSTEM;
      if (langParam === 'zh') {
        nextLang = AppLanguage.ZH_CN;
      } else if (langParam === 'en') {
        nextLang = AppLanguage.EN_US;
      }
      const nextSettings: UserSettings = copyUserSettings(this.snapshot.settings);
      nextSettings.appLanguage = nextLang;
      await this.handleUpdateSettings(nextSettings);
      out['ok'] = true;
      out['language'] = AppStrings.currentLanguageCode();
      return JSON.stringify(out);
    }
    if (method === 'accept_call') {
      const cid: string = JsonFieldReader.str(
        args,
        'callId',
        this.snapshot.incomingBanner !== null ? this.snapshot.incomingBanner.callId : ''
      );
      await this.acceptIncomingCall(cid);
      out['ok'] = true;
      return JSON.stringify(out);
    }
    if (method === 'decline_call') {
      const cid: string = JsonFieldReader.str(
        args,
        'callId',
        this.snapshot.incomingBanner !== null ? this.snapshot.incomingBanner.callId : ''
      );
      await this.declineIncomingCall(cid);
      out['ok'] = true;
      return JSON.stringify(out);
    }
    if (method === 'send_chat' || method === 'SendChatMessage') {
      this.meetingEngine.sendChatMessage(
        JsonFieldReader.str(args, 'text'),
        null,
        JsonFieldReader.str(args, 'recipientIdentity')
      );
      out['ok'] = true;
      out['chatCount'] = this.meetingEngine.getState().chatMessages.length;
      return JSON.stringify(out);
    }
    if (method === 'GetChatMessages') {
      const msgs = this.meetingEngine.getState().chatMessages;
      const arr: Array<Record<string, Object>> = [];
      for (let i: number = 0; i < msgs.length; i++) {
        const m = msgs[i];
        const row: Record<string, Object> = {};
        row['id'] = m.messageId;
        row['senderName'] = m.senderName;
        row['text'] = m.text;
        row['isLocal'] = m.isLocal;
        row['isPrivate'] = m.isPrivate === true;
        row['recalled'] = m.recalled === true;
        arr.push(row);
      }
      out['ok'] = true;
      out['messages'] = arr;
      return JSON.stringify(out);
    }
    if (method === 'get_e2ee_status' || method === 'GetE2eeState') {
      const rh: number = this.meetingEngine.getRoomHandle();
      if (rh > 0) {
        const es: NativeE2eeStatus = KernelNativeBridge.roomE2eeGetStatus(rh);
        out['ok'] = true;
        out['enabled'] = es.enabled;
        out['requiresEncryption'] = es.enabled;
        out['backendAvailable'] = es.backendAvailable;
        out['keyEpoch'] = es.keyEpoch;
        out['keyFingerprint'] = es.keyFingerprint;
        out['statusText'] = this.meetingEngine.getState().e2eeStatusText;
        out['canRecoverKey'] = this.meetingEngine.getState().e2eeRecoveryNeeded;
      } else {
        out['ok'] = true;
        out['enabled'] = false;
        out['requiresEncryption'] = false;
        out['backendAvailable'] = KernelNativeBridge.e2eeBackendAvailable();
      }
      return JSON.stringify(out);
    }
    if (method === 'SetE2eeKey') {
      const rawKey: string = JsonFieldReader.str(args, 'key', JsonFieldReader.str(args, 'e2eeKey'));
      if (rawKey.length === 0) {
        out['ok'] = false;
        out['error'] = 'key required';
        return JSON.stringify(out);
      }
      const st = this.meetingEngine.recoverE2eeWithPassphrase(rawKey);
      out['ok'] = st !== null;
      return JSON.stringify(out);
    }
    if (method === 'rotate_e2ee_key' || method === 'RotateE2eeKey') {
      const rh: number = this.meetingEngine.getRoomHandle();
      const rawKey: string = JsonFieldReader.str(args, 'key', JsonFieldReader.str(args, 'e2eeKey'));
      const keyIdx: number = JsonFieldReader.num(args, 'keyIndex', 1);
      if (rh > 0 && rawKey.length > 0) {
        const st = this.meetingEngine.recoverE2eeWithPassphrase(rawKey);
        out['ok'] = st !== null;
      } else if (rh > 0) {
        const rat = this.meetingEngine.ratchetE2eeKey(keyIdx);
        out['ok'] = rat !== null && rat.status === 0;
      } else {
        out['ok'] = false;
      }
      return JSON.stringify(out);
    }
    if (method === 'set_mic' || method === 'SetMicEnabled') {
      if (args['enabled'] !== undefined) {
        const desired: boolean = JsonFieldReader.bool(args, 'enabled', false);
        if (this.meetingEngine.getState().micEnabled !== desired) {
          await this.meetingEngine.toggleMicrophone(true);
        }
      } else {
        await this.meetingEngine.toggleMicrophone(true);
      }
      out['ok'] = true;
      out['enabled'] = this.meetingEngine.getState().micEnabled;
      out['micEnabled'] = this.meetingEngine.getState().micEnabled;
      return JSON.stringify(out);
    }
    if (method === 'set_camera' || method === 'SetCameraEnabled') {
      if (args['enabled'] !== undefined) {
        const desired: boolean = JsonFieldReader.bool(args, 'enabled', false);
        if (this.meetingEngine.getState().cameraEnabled !== desired) {
          await this.meetingEngine.toggleCamera(true);
        }
      } else {
        await this.meetingEngine.toggleCamera(true);
      }
      out['ok'] = true;
      out['enabled'] = this.meetingEngine.getState().cameraEnabled;
      out['cameraEnabled'] = this.meetingEngine.getState().cameraEnabled;
      return JSON.stringify(out);
    }
    if (method === 'StartScreenShare') {
      this.meetingEngine.setShareExcludeWindowIds(this.shareFloatingController.getSubWindowIds());
      const shareCfg = resolveSharePresetOptions(
        this.snapshot.shareOptions.highClarity,
        this.snapshot.shareOptions.captureSystemAudio,
        this.snapshot.shareOptions.privacyMode
      );
      await this.meetingEngine.toggleScreenShare(true, shareCfg);
      out['ok'] = this.meetingEngine.getState().screenShareEnabled;
      return JSON.stringify(out);
    }
    if (method === 'StopScreenShare') {
      await this.meetingEngine.stopScreenShare();
      out['ok'] = true;
      return JSON.stringify(out);
    }
    if (method === 'SetLayoutMode') {
      const modeRaw: string = JsonFieldReader.str(args, 'mode', 'grid').toLowerCase();
      this.viewportLayoutModeName = modeRaw;
      let modeInt: number = 0;
      if (modeRaw === 'speaker') modeInt = 1;
      else if (modeRaw === 'pip') modeInt = 2;
      this.viewportPageSize = Math.max(1, Math.min(49, JsonFieldReader.num(args, 'pageSize', this.viewportPageSize)));
      this.viewportPageIndex = 0;
      this.meetingEngine.updateViewportPlan(
        this.viewportPageSize,
        1280,
        720,
        this.meetingEngine.getState().pinnedParticipantId,
        [],
        modeInt,
        this.viewportPageIndex
      );
      out['ok'] = true;
      out['mode'] = this.viewportLayoutModeName;
      out['pageSize'] = this.viewportPageSize;
      return JSON.stringify(out);
    }
    if (method === 'SetViewportPage') {
      const nextPage: number = args['page'] !== undefined
        ? Math.max(0, JsonFieldReader.num(args, 'page', 0))
        : Math.max(0, this.viewportPageIndex + JsonFieldReader.num(args, 'delta', 0));
      this.viewportPageIndex = nextPage;
      let modeInt: number = 0;
      if (this.viewportLayoutModeName === 'speaker') modeInt = 1;
      else if (this.viewportLayoutModeName === 'pip') modeInt = 2;
      this.meetingEngine.updateViewportPlan(
        this.viewportPageSize,
        1280,
        720,
        this.meetingEngine.getState().pinnedParticipantId,
        [],
        modeInt,
        this.viewportPageIndex
      );
      out['ok'] = true;
      out['page'] = this.viewportPageIndex;
      return JSON.stringify(out);
    }
    if (method === 'GetMediaPlanSnapshot') {
      return this.meetingEngine.getMediaPlanSummaryJson();
    }
    if (method === 'GetTrackRenderStats') {
      const rh: number = this.meetingEngine.getRoomHandle();
      const qos = this.meetingEngine.getLatestQos();
      const share = this.meetingEngine.getState().screenShareEnabled;
      const surfaceId: string = JsonFieldReader.str(args, 'surfaceId');
      const renderObj: Record<string, Object> = {};
      renderObj['roomHandle'] = rh;
      if (surfaceId.length > 0) {
        try {
          const rm: NativeXComponentMetrics = KernelNativeBridge.getXComponentRenderMetrics(surfaceId);
          renderObj['bound'] = rm.bound;
          renderObj['renderedFrames'] = rm.renderedFrames;
          renderObj['droppedFrames'] = rm.droppedFrames;
          renderObj['width'] = rm.width;
          renderObj['height'] = rm.height;
        } catch (_xmErr) {}
      }
      const qosObj: Record<string, Object> = {};
      qosObj['rttMs'] = qos.rttMs;
      qosObj['jitterMs'] = qos.jitterMs;
      qosObj['packetLossPct'] = qos.packetLossPct;
      qosObj['outboundBitrateKbps'] = qos.outboundBitrateKbps;
      qosObj['inboundBitrateKbps'] = qos.inboundBitrateKbps;
      qosObj['encodeFps'] = qos.encodeFps;
      qosObj['decodeFps'] = qos.decodeFps;
      out['render'] = renderObj;
      out['screenShareActive'] = share;
      out['qos'] = qosObj;
      return JSON.stringify(out);
    }
    if (method === 'RequestAppQuit') {
      this.automationHost.publishEvent(AUTOMATION_SUB_GENERAL, 'AppShuttingDown', '{}');
      out['ok'] = true;
      this.performLogout('').finally(() => {
        try {
          this.context.terminateSelf();
        } catch (_qErr) {}
      });
      return JSON.stringify(out);
    }
    if (method === 'check_update') {
      await this.checkForUpdates();
      out['phase'] = this.snapshot.updateState.phase;
      return JSON.stringify(out);
    }
    out['error'] = `Unknown method: ${method}`;
    return JSON.stringify(out);
  }

  // --- AI Secrets, History, Profiles, Probes & Navigation ---

  private resolveAiSecretScopeKey(): string {
    const sess: AuthSession | null = this.snapshot.session;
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

  private async preloadProfileSecrets(settings: UserSettings): Promise<void> {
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

  private clearMemoryOnlyProfileSecrets(): void {
    const keysOnlyMemory: Array<string> = [];
    const s: UserSettings = this.snapshot.settings;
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

  private resolveChatSecretForProfile(settings: UserSettings, profile: AiAgentProfile): string {
    const scoped: string = this.aiSecretStore.getCachedSecret(this.scopedChatStorageKey(profile.id)).trim();
    if (scoped.length > 0) {
      return scoped;
    }
    if (this.resolveAiSecretScopeKey().length === 0) {
      const legacyGlobal: string = this.aiSecretStore.getCachedSecret(AiSecretStore.chatKey(profile.id)).trim();
      if (legacyGlobal.length > 0) {
        return legacyGlobal;
      }
    }
    return '';
  }

  private resolveSpeechSecretForProfile(settings: UserSettings, profile: AiSpeechProfile): string {
    const scoped: string = this.aiSecretStore.getCachedSecret(this.scopedSpeechStorageKey(profile.id)).trim();
    if (scoped.length > 0) {
      return scoped;
    }
    if (this.resolveAiSecretScopeKey().length === 0) {
      const legacyGlobal: string = this.aiSecretStore.getCachedSecret(AiSecretStore.speechKey(profile.id)).trim();
      if (legacyGlobal.length > 0) {
        return legacyGlobal;
      }
    }
    return '';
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

  private syncSecretAndEngineSettings(settings: UserSettings): void {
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
    this.patchSnapshot({
      hasChatSecret: hasChat,
      hasSpeechSecret: hasSpeech,
      copilotEndpointConfigured: configured,
      copilotProfileSummary: summary,
      savedChatKeyMismatch: mismatch
    });
  }

  private resolveAiHistoryScopeKey(): string {
    const sess: AuthSession | null = this.snapshot.session;
    if (sess === null) {
      return AiSessionHistoryStore.resolveScopeKey('', '');
    }
    return AiSessionHistoryStore.resolveScopeKey(sess.serverBaseUrl, sess.userId);
  }

  private loadAiHistoryForCurrentAccount(): void {
    if (this.historySaveTimerId >= 0) {
      clearTimeout(this.historySaveTimerId);
      this.historySaveTimerId = -1;
    }
    const loaded: PersistedCopilotHistory = this.aiHistoryStore.load(this.resolveAiHistoryScopeKey());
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
    this.assistantSession.restorePersistedState(state);
    this.assistantSession.setChatMode(this.snapshot.settings.aiChatMode);
    this.patchSnapshot({
      copilotMessages: this.assistantSession.getMessages(),
      copilotConversationState: this.assistantSession.getConversationState()
    });
  }

  private scheduleAiHistorySave(): void {
    const activeChat: AiAgentProfile = activeChatProfile(this.snapshot.settings);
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

  private flushAiHistoryNow(): void {
    if (this.historySaveTimerId >= 0) {
      clearTimeout(this.historySaveTimerId);
      this.historySaveTimerId = -1;
    }
    const activeChat: AiAgentProfile = activeChatProfile(this.snapshot.settings);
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
    this.aiHistoryStore.save(this.resolveAiHistoryScopeKey(), historyData);
  }

  private abortPendingProbes(): void {
    if (this.activeChatProbeReq !== null) {
      try {
        this.activeChatProbeReq.destroy();
      } catch (_err) {}
      this.activeChatProbeReq = null;
    }
    if (this.activeSpeechProbeReq !== null) {
      try {
        this.activeSpeechProbeReq.destroy();
      } catch (_err2) {}
      this.activeSpeechProbeReq = null;
    }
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
    try {
      await this.aiSecretStore.setSecret(keyName, cleanSecret, policy);
    } catch (_err) {
      this.patchSnapshot({ statusBannerText: AppStrings.get('storage_credential_save_failed') });
    }
    this.syncSecretAndEngineSettings(this.snapshot.settings);
  }

  public async clearProfileSecret(scope: AiSettingsProfileScope, profileId: string): Promise<void> {
    const cleanId: string = profileId.trim();
    const keyName: string = scope === 'chat'
      ? this.scopedChatStorageKey(cleanId)
      : this.scopedSpeechStorageKey(cleanId);
    try {
      await this.aiSecretStore.deleteSecret(keyName);
    } catch (_err) {}

    const cur: UserSettings = this.snapshot.settings;
    if (scope === 'chat' && activeChatProfile(cur).id === cleanId && cur.assistantApiKey.length > 0) {
      const next: UserSettings = copyUserSettings(cur);
      next.assistantApiKey = '';
      await this.handleUpdateSettings(next);
      return;
    }
    if (scope === 'speech' && activeSpeechProfile(cur).id === cleanId && cur.whisperFallbackApiKey.length > 0) {
      const next: UserSettings = copyUserSettings(cur);
      next.whisperFallbackApiKey = '';
      await this.handleUpdateSettings(next);
      return;
    }
    this.syncSecretAndEngineSettings(this.snapshot.settings);
  }

  public async changeSecretPolicy(
    scope: AiSettingsProfileScope,
    profileId: string,
    policy: AiSecretStoragePolicy
  ): Promise<void> {
    const cleanId: string = profileId.trim();
    const next: UserSettings = copyUserSettings(this.snapshot.settings);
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
    } catch (_err) {}
    await this.handleUpdateSettings(next);
  }

  public async selectProfile(scope: AiSettingsProfileScope, id: string): Promise<void> {
    const cleanId: string = id.trim();
    if (cleanId.length === 0) {
      return;
    }
    const next: UserSettings = copyUserSettings(this.snapshot.settings);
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
      this.patchSnapshot({ chatProbeResult: createIdleCopilotProbeResult() });
    } else {
      const list: Array<AiSpeechProfile> = effectiveSpeechProfiles(next);
      for (let i: number = 0; i < list.length; i++) {
        if (list[i].id === cleanId) {
          next.activeAiSpeechProfileId = cleanId;
          next.whisperFallbackUrl = list[i].endpointUrl;
          break;
        }
      }
      this.patchSnapshot({ speechProbeResult: createIdleCopilotProbeResult() });
    }
    await this.handleUpdateSettings(next);
  }

  public async createProfile(scope: AiSettingsProfileScope): Promise<void> {
    const next: UserSettings = copyUserSettings(this.snapshot.settings);
    const isZh: boolean = AppStrings.currentLanguageCode() === 'zh';
    const newId: string = `${scope}_${Date.now()}`;
    if (scope === 'chat') {
      const list: Array<AiAgentProfile> = effectiveChatProfiles(next);
      if (list.length >= MAX_AI_PROFILES) {
        return;
      }
      const created: AiAgentProfile = createDefaultAiAgentProfile(newId);
      created.name = isZh ? `配置 ${list.length + 1}` : `Profile ${list.length + 1}`;
      list.push(created);
      next.aiProfiles = list;
      next.activeAiProfileId = newId;
      next.assistantEndpointUrl = created.endpointUrl;
      next.assistantModel = created.model;
      this.patchSnapshot({ chatProbeResult: createIdleCopilotProbeResult() });
    } else {
      const list: Array<AiSpeechProfile> = effectiveSpeechProfiles(next);
      if (list.length >= MAX_AI_PROFILES) {
        return;
      }
      const created: AiSpeechProfile = createDefaultAiSpeechProfile(newId);
      created.name = isZh ? `语音配置 ${list.length + 1}` : `Speech Profile ${list.length + 1}`;
      list.push(created);
      next.aiSpeechProfiles = list;
      next.activeAiSpeechProfileId = newId;
      next.whisperFallbackUrl = created.endpointUrl;
      this.patchSnapshot({ speechProbeResult: createIdleCopilotProbeResult() });
    }
    await this.handleUpdateSettings(next);
  }

  public async duplicateProfile(scope: AiSettingsProfileScope, id: string): Promise<void> {
    const next: UserSettings = copyUserSettings(this.snapshot.settings);
    const newId: string = `${scope}_${Date.now()}`;
    if (scope === 'chat') {
      const list: Array<AiAgentProfile> = effectiveChatProfiles(next);
      if (list.length >= MAX_AI_PROFILES) {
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
      } catch (_err) {}
      this.patchSnapshot({ chatProbeResult: createIdleCopilotProbeResult() });
    } else {
      const list: Array<AiSpeechProfile> = effectiveSpeechProfiles(next);
      if (list.length >= MAX_AI_PROFILES) {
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
      } catch (_err2) {}
      this.patchSnapshot({ speechProbeResult: createIdleCopilotProbeResult() });
    }
    await this.handleUpdateSettings(next);
  }

  public async deleteProfile(scope: AiSettingsProfileScope, id: string): Promise<void> {
    const cleanId: string = id.trim();
    let next: UserSettings = copyUserSettings(this.snapshot.settings);
    if (scope === 'chat') {
      if (effectiveChatProfiles(next).length <= 1) {
        return;
      }
      next = removeChatProfileAndCleanRefs(next, cleanId);
      try {
        await this.aiSecretStore.deleteSecret(this.scopedChatStorageKey(cleanId));
      } catch (_err) {}
      this.patchSnapshot({ chatProbeResult: createIdleCopilotProbeResult() });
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
      } catch (_err2) {}
      this.patchSnapshot({ speechProbeResult: createIdleCopilotProbeResult() });
    }
    await this.handleUpdateSettings(next);
  }

  public async probeChatProfile(profile: AiAgentProfile, draftKey?: string): Promise<void> {
    if (this.activeChatProbeReq !== null) {
      try {
        this.activeChatProbeReq.destroy();
      } catch (_e) {}
      this.activeChatProbeReq = null;
    }
    this.chatProbeEpoch += 1;
    const myEpoch: number = this.chatProbeEpoch;
    const key: string = draftKey !== undefined && draftKey.trim().length > 0
      ? draftKey.trim()
      : this.resolveChatSecretForProfile(this.snapshot.settings, profile);

    this.patchSnapshot({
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
          } catch (_dErr) {}
        }
      }
    );
    if (myEpoch === this.chatProbeEpoch) {
      this.activeChatProbeReq = null;
      this.patchSnapshot({ chatProbeResult: result });
    }
  }

  public async probeSpeechProfile(endpointUrl: string, model: string, draftKey?: string): Promise<void> {
    if (this.activeSpeechProbeReq !== null) {
      try {
        this.activeSpeechProbeReq.destroy();
      } catch (_e) {}
      this.activeSpeechProbeReq = null;
    }
    this.speechProbeEpoch += 1;
    const myEpoch: number = this.speechProbeEpoch;
    const s: UserSettings = this.snapshot.settings;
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

    this.patchSnapshot({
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
          } catch (_dErr) {}
        }
      },
      activeSpeech.language.trim().length > 0 ? activeSpeech.language.trim() : s.aiVoiceInputLanguage,
      !isFollow,
      s.allowHttpCleartext
    );
    if (myEpoch === this.speechProbeEpoch) {
      this.activeSpeechProbeReq = null;
      this.patchSnapshot({ speechProbeResult: result });
    }
  }

  public clearCurrentAccountAiHistory(): void {
    if (this.historySaveTimerId >= 0) {
      clearTimeout(this.historySaveTimerId);
      this.historySaveTimerId = -1;
    }
    this.aiHistoryStore.clear(this.resolveAiHistoryScopeKey());
    this.assistantSession.restorePersistedState({
      activeSessionId: '',
      sessions: []
    });
    this.patchSnapshot({
      copilotMessages: this.assistantSession.getMessages(),
      copilotConversationState: this.assistantSession.getConversationState()
    });
  }

  public navigateToAiSettingsFromCopilot(
    caller: 'lobby' | 'meeting',
    subTab: AiSettingsSubTab = 'config',
    highlightItemId?: string
  ): void {
    this.callerBeforeAiSettings = caller;
    this.patchSnapshot({
      activeTab: 'settings',
      activeRoute: AppSecondaryRoute.NONE,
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
    const nextResetNonce: number = this.snapshot.settingsResetToRootNonce + 1;
    if (caller === 'meeting' && this.snapshot.inMeeting) {
      this.patchSnapshot({
        activeTab: 'meeting',
        activeRoute: AppSecondaryRoute.NONE,
        settingsNavRequest: null,
        settingsInSubPage: false,
        settingsResetToRootNonce: nextResetNonce,
        reopenMeetingCopilotNonce: this.snapshot.reopenMeetingCopilotNonce + 1
      });
      return;
    }
    this.patchSnapshot({
      activeTab: 'home',
      activeRoute: AppSecondaryRoute.NONE,
      settingsNavRequest: null,
      settingsInSubPage: false,
      settingsResetToRootNonce: nextResetNonce,
      reopenLobbyCopilotNonce: this.snapshot.reopenLobbyCopilotNonce + 1
    });
  }

  // --- AI Copilot (35 tools) & 20-Item Meeting Minutes History ---

  public async pickCopilotImages(): Promise<void> {
    const cur: Array<CopilotImageAttachment> = this.snapshot.copilotPendingImages;
    const remaining: number = MAX_COPILOT_IMAGES_PER_MESSAGE - cur.length;
    if (remaining <= 0) {
      this.patchSnapshot({ statusBannerText: AppStrings.get('copilot_image_limit_toast') });
      return;
    }
    try {
      const res = await AiImageAttachmentProcessor.pickAndProcessImages(remaining);
      if (res.images.length > 0) {
        const merged: Array<CopilotImageAttachment> = cur.concat(res.images).slice(0, MAX_COPILOT_IMAGES_PER_MESSAGE);
        this.patchSnapshot({ copilotPendingImages: merged });
      }
      if (res.skippedOversizeCount > 0) {
        this.patchSnapshot({ statusBannerText: AppStrings.get('copilot_image_too_large_toast') });
      } else if (res.failedCount > 0 && res.images.length === 0) {
        this.patchSnapshot({ statusBannerText: AppStrings.get('copilot_image_process_failed') });
      }
    } catch (_pickErr) {
      this.patchSnapshot({ statusBannerText: AppStrings.get('copilot_image_process_failed') });
    }
  }

  public removePendingCopilotImage(imageId: string): void {
    const next: Array<CopilotImageAttachment> = [];
    const cur: Array<CopilotImageAttachment> = this.snapshot.copilotPendingImages;
    for (let i: number = 0; i < cur.length; i++) {
      if (cur[i].id !== imageId) {
        next.push(cur[i]);
      }
    }
    this.patchSnapshot({ copilotPendingImages: next });
  }

  public clearPendingCopilotImages(): void {
    if (this.snapshot.copilotPendingImages.length > 0) {
      this.patchSnapshot({ copilotPendingImages: [] });
    }
  }

  public toggleCopilotVoiceInput(target: VoiceInputTarget): void {
    const cur: VoiceInputUiState = this.voiceInputController.getState();
    if (cur.target === target && cur.phase !== VoiceInputPhase.IDLE) {
      this.voiceInputController.stop().catch(() => {});
      return;
    }
    const s: UserSettings = this.snapshot.settings;
    const activeChat: AiAgentProfile = activeChatProfile(s);
    const resolvedSpeech: AiSpeechProfile = resolveSpeechProfileForRuntime(s);
    const isCustomSpeech: boolean = s.aiSpeechSourceMode === AiSpeechSourceMode.CUSTOM_PROFILE;
    const chatSecret: string = this.resolveChatSecretForProfile(s, activeChat);
    const speechSecret: string = isCustomSpeech
      ? this.resolveSpeechSecretForProfile(s, resolvedSpeech)
      : chatSecret;
    const uiLangTag: string = AppStrings.currentLanguageCode() === 'zh' ? 'zh-CN' : 'en-US';
    this.voiceInputController.start({
      target: target,
      mode: s.aiVoiceInputMode,
      endpoint: activeChat.endpointUrl,
      customSpeechEndpoint: isCustomSpeech ? resolvedSpeech.endpointUrl : '',
      apiKey: chatSecret,
      customSpeechModel: resolvedSpeech.model,
      customSpeechApiKey: isCustomSpeech ? speechSecret : '',
      inMeeting: this.snapshot.inMeeting,
      meetingMicActive: this.snapshot.inMeeting && this.snapshot.meetingState.micEnabled,
      e2eeEnabled: this.isE2eeEnabled(),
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
    }).catch(() => {});
  }

  public cancelCopilotVoiceInput(): void {
    this.voiceInputController.cancel().catch(() => {});
  }

  public clearCopilotVoiceInputError(): void {
    this.voiceInputController.clearError();
  }

  public askCopilot(prompt: string): void {
    this.sendCopilotPrompt(prompt, this.assistantSession.getActiveChips());
  }

  public sendCopilotPrompt(prompt: string, contextChips?: Array<CopilotContextChipKind>): void {
    const s: UserSettings = this.snapshot.settings;
    const profile: AiAgentProfile = activeChatProfile(s);
    const apiKey: string = this.resolveChatSecretForProfile(s, profile);
    const images: Array<CopilotImageAttachment> = this.snapshot.copilotPendingImages.slice();
    if (prompt.trim().length === 0 && images.length === 0 && (contextChips === undefined || contextChips.length === 0)) {
      return;
    }
    if (images.length > 0) {
      this.patchSnapshot({ copilotPendingImages: [] });
    }
    this.assistantSession.askWithProfile(
      prompt,
      this,
      profile,
      apiKey,
      contextChips,
      undefined,
      images
    ).catch(() => {});
  }

  public isCopilotEndpointConfigured(): boolean {
    return this.snapshot.copilotEndpointConfigured;
  }

  public getCopilotSlashCommands(prefix: string = '', inMeeting: boolean = this.snapshot.inMeeting): Array<CopilotSlashCommand> {
    return this.assistantSession.getSlashCommands(prefix, inMeeting);
  }

  public getCopilotQuickPromptHints(inMeeting: boolean = this.snapshot.inMeeting): Array<string> {
    const isZh: boolean = AppStrings.currentLanguageCode() === 'zh';
    if (inMeeting) {
      return isZh
        ? ['总结刚才讨论的重点与待办', '检查当前会议网络与音视频状态', '列出参会人员与未静音成员']
        : ['Summarize recent discussion and action items', 'Diagnose current meeting network and media', 'List participants and active microphones'];
    }
    return isZh
      ? ['查看我接下来的预约会议', '帮我查找联系人并拨打视频通话', '检查入会默认音视频与字幕偏好']
      : ['Show my upcoming scheduled meetings', 'Find a contact and start a video call', 'Check my default join media preferences'];
  }

  public changeCopilotChatMode(mode: AiChatMode): void {
    this.assistantSession.setChatMode(mode);
    if (this.snapshot.settings.aiChatMode !== mode) {
      const next: UserSettings = copyUserSettings(this.snapshot.settings);
      next.aiChatMode = mode;
      this.handleUpdateSettings(next).catch(() => {});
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
    ).catch(() => {});
  }

  public retryCopilotLastTurn(): void {
    const s: UserSettings = this.snapshot.settings;
    const profile: AiAgentProfile = activeChatProfile(s);
    const apiKey: string = this.resolveChatSecretForProfile(s, profile);
    this.assistantSession.retryLastTurn(this, profile, apiKey).catch(() => {});
  }

  public regenerateCopilotMessage(messageId: string): void {
    const s: UserSettings = this.snapshot.settings;
    const profile: AiAgentProfile = activeChatProfile(s);
    const apiKey: string = this.resolveChatSecretForProfile(s, profile);
    this.assistantSession.regenerateMessage(messageId, this, profile, apiKey).catch(() => {});
  }

  public editAndResendCopilotMessage(
    messageId: string,
    newText: string,
    chips: Array<CopilotContextChipKind>
  ): void {
    const s: UserSettings = this.snapshot.settings;
    const profile: AiAgentProfile = activeChatProfile(s);
    const apiKey: string = this.resolveChatSecretForProfile(s, profile);
    this.assistantSession.editAndResendMessage(messageId, newText, this, chips, profile, apiKey).catch(() => {});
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
    if (this.snapshot.settings.captionDisplayMode === mode) {
      return;
    }
    const next: UserSettings = copyUserSettings(this.snapshot.settings);
    next.captionDisplayMode = mode;
    this.handleUpdateSettings(next).catch(() => {});
  }

  public cancelCopilot(): void {
    this.assistantSession.cancel();
  }

  public confirmCopilotAction(actionId: string): void {
    this.assistantSession.confirmPendingAction(actionId, this).catch(() => {});
  }

  public rejectCopilotAction(actionId: string): void {
    this.assistantSession.rejectPendingAction(actionId);
  }

  public clearCopilot(): void {
    this.assistantSession.clear();
  }

  public saveGeneratedMinutes(minutes: StructuredMeetingMinutes): void {
    const meetingId: string = this.snapshot.meetingState.meetingId;
    const item: SavedMeetingMinutesItem = AiMeetingMinutes.buildSavedItem(meetingId, minutes);
    const updated: Array<SavedMeetingMinutesItem> = this.minutesHistoryStore.saveItem(
      this.context.filesDir,
      item
    );
    this.patchSnapshot({ savedMinutesList: updated });
  }

  public deleteSavedMinutes(id: string): void {
    const updated: Array<SavedMeetingMinutesItem> = this.minutesHistoryStore.deleteById(
      this.context.filesDir,
      id
    );
    this.patchSnapshot({ savedMinutesList: updated });
  }

  public exportSavedMinutesMarkdown(item: SavedMeetingMinutesItem): void {
    const cleanTitle: string = item.meetingTitle.length > 0 ? item.meetingTitle : 'minutes';
    const safeName: string = cleanTitle.replace(/[^A-Za-z0-9_\-\u4e00-\u9fa5]/g, '_');
    OhosFileExporter.saveTextWithPicker(
      this.context,
      `${safeName}.md`,
      item.markdown
    ).catch(() => {});
  }

  public cancelAiMeetingMinutes(): void {
    if (this.autoMinutesDebounceTimerId >= 0) {
      clearTimeout(this.autoMinutesDebounceTimerId);
      this.autoMinutesDebounceTimerId = -1;
    }
    if (this.autoMinutesCancelHandle !== null) {
      try {
        this.autoMinutesCancelHandle.cancel();
      } catch (_cErr) {}
      this.autoMinutesCancelHandle = null;
    }
    this.autoMinutesInFlight = false;
    if (this.snapshot.minutesGenerating) {
      this.patchSnapshot({ minutesGenerating: false });
    }
  }

  private scheduleAutoMeetingMinutesRefresh(snap: MeetingUiState): void {
    if (this.autoMinutesDebounceTimerId >= 0) {
      clearTimeout(this.autoMinutesDebounceTimerId);
    }
    this.autoMinutesDebounceTimerId = setTimeout(() => {
      this.autoMinutesDebounceTimerId = -1;
      if (this.snapshot.inMeeting && this.snapshot.settings.copilotAutoMinutes) {
        this.runAutoMeetingMinutes(this.meetingEngine.getState(), false);
      }
    }, 8000);
    void snap;
  }

  private autoSaveMeetingMinutesIfEnabled(snap: MeetingUiState): void {
    this.runAutoMeetingMinutes(snap, true);
  }

  private runAutoMeetingMinutes(snap: MeetingUiState, showSavedBanner: boolean): void {
    const s: UserSettings = this.snapshot.settings;
    if (!s.copilotAutoMinutes || this.autoMinutesInFlight) {
      return;
    }
    if (snap.transcripts.length === 0 && snap.chatMessages.length === 0) {
      return;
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
    const allowCloud: boolean = !snap.e2eeEnabled;

    const cancelHandle: StreamCancelHandle = { cancel: () => {} };
    this.autoMinutesCancelHandle = cancelHandle;
    this.autoMinutesInFlight = true;
    this.patchSnapshot({
      minutesGenerating: true,
      minutesErrorText: ''
    });

    AiMeetingMinutes.generate(
      title,
      segCopy,
      ep,
      key,
      model,
      (): boolean => allowCloud,
      chatCopy,
      {
        protocol: activeProf.protocol,
        customHeaders: activeProf.customHeaders,
        connectTimeoutMs: activeProf.connectTimeoutMs,
        idleTimeoutMs: activeProf.idleTimeoutMs,
        reasoningEffort: activeProf.reasoningEffort,
        temperature: activeProf.temperature,
        meetingNumber: snap.meetingNumber,
        cancelHandle: cancelHandle
      }
    ).then((minutes: StructuredMeetingMinutes) => {
      const savedItem: SavedMeetingMinutesItem = AiMeetingMinutes.buildSavedItem(meetingId, minutes);
      const updated: Array<SavedMeetingMinutesItem> = this.minutesHistoryStore.saveItem(
        this.context.filesDir,
        savedItem
      );
      const sourceLabel: string =
        minutes.minutesSource === MeetingMinutesSource.AI_GENERATED || minutes.source === 'llm_enhanced'
          ? AppStrings.get('minutes_source_ai')
          : (minutes.minutesSource === MeetingMinutesSource.MANUAL
              ? AppStrings.get('minutes_source_manual')
              : AppStrings.get('minutes_source_local_auto'));
      const errMsg: string = minutes.errorMessage.trim().length > 0
        ? AppStrings.format('minutes_cloud_failed_notice', minutes.errorMessage.trim())
        : '';
      this.patchSnapshot({
        savedMinutesList: updated,
        minutesGenerating: false,
        minutesErrorText: errMsg,
        minutesSourceLabel: sourceLabel,
        statusBannerText: showSavedBanner ? AppStrings.get('minutes_auto_saved') : undefined
      });
    }).catch((err: Error) => {
      const msg: string = err instanceof Error ? err.message : String(err);
      this.patchSnapshot({
        minutesGenerating: false,
        minutesErrorText: msg.trim().length > 0
          ? AppStrings.format('minutes_cloud_failed_notice', msg.trim())
          : ''
      });
    }).finally(() => {
      this.autoMinutesInFlight = false;
      this.autoMinutesCancelHandle = null;
    });
  }

  private resolveDirectoryDisplayName(userId: string): string {
    if (userId.length === 0) {
      return '';
    }
    const friends: Array<ContactUser> = this.snapshot.directory.friends;
    for (let i: number = 0; i < friends.length; i++) {
      if (friends[i].userId === userId) {
        if (friends[i].remark.trim().length > 0) return friends[i].remark.trim();
        if (friends[i].nickname.trim().length > 0) return friends[i].nickname.trim();
      }
    }
    return this.findMemberNameInDepts(this.latestOrgTree.departments, userId);
  }

  private findMemberNameInDepts(depts: Array<OrgDepartment>, userId: string): string {
    for (let i: number = 0; i < depts.length; i++) {
      const members: Array<OrgMember> = depts[i].members;
      for (let j: number = 0; j < members.length; j++) {
        if (members[j].userId === userId && members[j].nickname.trim().length > 0) {
          return members[j].nickname.trim();
        }
      }
      const nested: string = this.findMemberNameInDepts(depts[i].childDepartments, userId);
      if (nested.length > 0) {
        return nested;
      }
    }
    return '';
  }

  private findOrgMembersRecursive(depts: Array<OrgDepartment>, deptId: string): Array<OrgMember> {
    for (let i: number = 0; i < depts.length; i++) {
      if (depts[i].departmentId === deptId) {
        return depts[i].members;
      }
      const sub: Array<OrgMember> = this.findOrgMembersRecursive(depts[i].childDepartments, deptId);
      if (sub.length > 0) {
        return sub;
      }
    }
    return [];
  }

  public isInMeeting(): boolean {
    return this.snapshot.inMeeting;
  }

  public isE2eeEnabled(): boolean {
    return this.snapshot.inMeeting && this.snapshot.meetingState.e2eeEnabled;
  }

  public getRestrictedDeptIds(): Array<string> {
    return this.orgTreeModel.getRestrictedDepartmentIds();
  }

  public isE2eeContextAuthorized(): boolean {
    return this.assistantSession.isE2eeContextAuthorized();
  }

  public getQosSnapshot(): QosMetricsSnapshot {
    return this.meetingEngine.getLatestQos();
  }

  public isHost(): boolean {
    const m: MeetingUiState = this.snapshot.meetingState;
    return m.localRole === ParticipantRole.HOST;
  }

  public areActionsAllowed(): boolean {
    return this.snapshot.settings.copilotAllowActions;
  }

  public areAccountToolsAllowed(): boolean {
    return this.snapshot.settings.copilotAllowAccountTools && this.snapshot.session !== null;
  }

  public getMeetingState(): MeetingUiState {
    return this.meetingEngine.getState();
  }

  public getSettings(): UserSettings {
    return this.snapshot.settings;
  }

  public getProfile(): UserProfile | null {
    return this.snapshot.profile;
  }

  public getScheduledMeetings(): Array<ScheduledMeetingItem> {
    return this.snapshot.catalog.upcomingMeetings;
  }

  public getContacts(): Array<ContactUser> {
    return this.snapshot.directory.friends;
  }

  public isStarredContact(userId: string): boolean {
    return this.starredIds.has(userId);
  }

  public getGroups(): Array<GroupInfo> {
    return this.snapshot.directory.groups;
  }

  public getDepartments(): Array<OrgDepartment> {
    return this.latestOrgTree.departments;
  }

  public getDeptMembers(deptId: string): Array<OrgMember> {
    return this.findOrgMembersRecursive(this.latestOrgTree.departments, deptId);
  }

  public getContactRequests(): Array<FriendRequestItem> {
    return this.snapshot.directory.friendRequests;
  }

  public getAppUpdateUiState(): AppUpdateUiState {
    return this.snapshot.updateState;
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
    const camFacing: string = this.snapshot.settings.preferFrontCamera ? 'front' : 'back';
    return {
      cameraFacing: camFacing,
      audioRoute: activeRouteStr,
      availableRoutes: available,
      micEnabled: this.snapshot.meetingState.micEnabled,
      cameraEnabled: this.snapshot.meetingState.cameraEnabled,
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
      preferFrontCamera: this.snapshot.settings.preferFrontCamera,
      activeAudioRoute: activeRouteStr
    };
  }

  public async checkForUpdatesNow(): Promise<AppUpdateUiState> {
    await this.checkForUpdates();
    return this.snapshot.updateState;
  }

  public async executePreparedAction(toolId: string, argsJson: string): Promise<string> {
    return this.executeAssistantWriteTool(toolId, argsJson);
  }

  private async executeAssistantWriteTool(toolId: string, argsJson: string): Promise<string> {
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
        this.openSecondaryRoute(AppSecondaryRoute.WHITEBOARD);
      } else if (act === 'set_screen_share_quality') {
        const res: string = JsonFieldReader.str(args, 'resolution', '1080p');
        const nextShare: ShareProtectionOptions = copyShareProtectionOptions(this.snapshot.shareOptions);
        nextShare.highClarity = res === '1440p' || JsonFieldReader.num(args, 'fps', 30) === 20;
        this.updateShareOptions(nextShare);
      }
      return JSON.stringify({ ok: true, action: act });
    }
    if (toolId === 'leave_meeting') {
      const endAll: boolean = JsonFieldReader.bool(args, 'end_for_all', false);
      await this.leaveOrEndMeeting(endAll);
      return JSON.stringify({ ok: true, endForAll: endAll });
    }
    if (toolId === 'moderate_participants') {
      const mState: MeetingUiState = this.meetingEngine.getState();
      if (!this.snapshot.inMeeting || mState.meetingId.length === 0) {
        return JSON.stringify({ ok: false, error: 'In-meeting only operation.' });
      }
      if (!this.isHost()) {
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
        await this.transferMeetingHost(targetId);
        return JSON.stringify({ ok: true, action: act, targetUserId: targetId });
      }
      if (act === 'kick_participant') {
        const kickReason: string = JsonFieldReader.str(args, 'reason').trim();
        await this.removeMeetingParticipant(targetId);
        return JSON.stringify({ ok: true, action: act, targetUserId: targetId, reason: kickReason });
      }
      return JSON.stringify({ ok: false, error: `Unsupported moderation action: ${act}` });
    }
    if (toolId === 'update_client_preferences' || toolId === 'set_join_media_preferences') {
      const next: UserSettings = copyUserSettings(this.snapshot.settings);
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
        if (rawTheme === 'dark' || rawTheme === 'obsidian') {
          next.appearanceMode = AppearanceMode.OBSIDIAN;
        } else if (rawTheme === 'teal') {
          next.appearanceMode = AppearanceMode.TEAL;
        } else if (rawTheme === 'light' || rawTheme === 'business_light') {
          next.appearanceMode = AppearanceMode.BUSINESS_LIGHT;
        }
      }
      if (args['audio_route'] !== undefined) {
        const rawRoute: string = JsonFieldReader.str(args, 'audio_route').toLowerCase();
        const routeKind: AudioRouteKind = rawRoute === 'earpiece'
          ? AudioRouteKind.EARPIECE
          : (rawRoute === 'bluetooth' || rawRoute === 'bluetooth_sco'
              ? AudioRouteKind.BLUETOOTH
              : AudioRouteKind.SPEAKER);
        this.meetingEngine.getAudioRouteController().selectRoute(routeKind);
      }
      if (args['share_privacy_shield'] !== undefined || args['share_quality_mode'] !== undefined) {
        const nextShare: ShareProtectionOptions = copyShareProtectionOptions(this.snapshot.shareOptions);
        if (args['share_privacy_shield'] !== undefined) {
          nextShare.privacyMode = JsonFieldReader.bool(args, 'share_privacy_shield', nextShare.privacyMode);
        }
        if (args['share_quality_mode'] !== undefined) {
          const rawQ: string = JsonFieldReader.str(args, 'share_quality_mode').toLowerCase();
          nextShare.highClarity = rawQ === 'clarity' || rawQ === 'high' || rawQ === '1080p' || rawQ === '1440p';
        }
        this.updateShareOptions(nextShare);
      }
      await this.handleUpdateSettings(next);
      return JSON.stringify({ ok: true });
    }
    if (toolId === 'control_app_update') {
      const act: string = JsonFieldReader.str(args, 'action').trim();
      if (act === 'install' && this.snapshot.inMeeting) {
        return JSON.stringify({ ok: false, error: AppStrings.get('tool_err_update_blocked_in_meeting') });
      }
      if (act === 'cancel') {
        this.cancelUpdateDownload();
      } else {
        this.triggerUpdateAction();
      }
      return JSON.stringify({ ok: true, action: act });
    }
    if (toolId === 'join_or_start_meeting') {
      const mode: string = JsonFieldReader.str(args, 'mode');
      const micOn: boolean = args['enable_microphone_on_join'] !== undefined
        ? JsonFieldReader.bool(args, 'enable_microphone_on_join', this.snapshot.settings.defaultMicOn)
        : this.snapshot.settings.defaultMicOn;
      const camOn: boolean = args['enable_camera_on_join'] !== undefined
        ? JsonFieldReader.bool(args, 'enable_camera_on_join', this.snapshot.settings.defaultCameraOn)
        : this.snapshot.settings.defaultCameraOn;
      if (mode === 'quick_meeting') {
        const quickTitle: string = JsonFieldReader.str(args, 'title');
        const quickDur: number = JsonFieldReader.num(args, 'duration_minutes', 60);
        const started: boolean = await this.createImmediateMeetingWithOptions(
          micOn,
          camOn,
          this.snapshot.settings.e2eeEnabled,
          '',
          quickTitle,
          quickDur
        );
        return JSON.stringify({ ok: started, title: quickTitle });
      }
      const meetingId: string = JsonFieldReader.str(args, 'meeting_id').trim();
      const pwd: string = JsonFieldReader.str(args, 'password');
      const joined: boolean = await this.joinMeeting(
        meetingId,
        pwd,
        micOn,
        camOn,
        this.snapshot.settings.e2eeEnabled,
        ''
      );
      return JSON.stringify({ ok: joined, meetingId: meetingId });
    }
    if (toolId === 'schedule_meeting' || toolId === 'update_scheduled_meeting') {
      const session: AuthSession | null = this.snapshot.session;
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
          this.snapshot.settings.e2eeEnabled
        );
        await this.refreshProfileAndCatalog(this.authRevision);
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
        await this.refreshProfileAndCatalog(this.authRevision);
        return JSON.stringify({ ok: res.ok, meetingId: meetingId, error: res.ok ? undefined : res.errMsg });
      }
    }
    if (toolId === 'cancel_scheduled_meeting') {
      const meetingId: string = JsonFieldReader.str(args, 'meeting_id').trim();
      await this.cancelScheduledMeeting(meetingId);
      return JSON.stringify({ ok: true, meetingId: meetingId });
    }
    if (toolId === 'manage_contact_group') {
      const act: string = JsonFieldReader.str(args, 'action').trim();
      let groupId: string = JsonFieldReader.str(args, 'group_id').trim();
      const name: string = JsonFieldReader.str(args, 'name').trim();
      if (groupId.length === 0) {
        const curName: string = JsonFieldReader.str(args, 'current_name').trim().toLowerCase();
        const groups: Array<GroupInfo> = this.snapshot.directory.groups;
        for (let i: number = 0; i < groups.length; i++) {
          if (groups[i].groupName.trim().toLowerCase() === curName) {
            groupId = groups[i].groupId;
            break;
          }
        }
      }
      const sortOrder: number = act === 'create'
        ? this.snapshot.directory.groups.length + 1
        : JsonFieldReader.num(args, 'sort_order', 0);
      await this.manageContactGroup(act, groupId, name, sortOrder);
      return JSON.stringify({ ok: true, action: act, groupId: groupId });
    }
    if (toolId === 'update_contact_relation') {
      const targetId: string = JsonFieldReader.str(args, 'target_user_id').trim();
      const act: string = JsonFieldReader.str(args, 'action', 'update');
      if (act === 'remove') {
        await this.removeContactRelation(targetId);
      } else {
        if (args['is_favorite'] !== undefined) {
          await this.toggleStarredContact(targetId, JsonFieldReader.bool(args, 'is_favorite', false));
        }
        if (args['is_blocked'] !== undefined) {
          await this.updateContactBlocked(targetId, JsonFieldReader.bool(args, 'is_blocked', false));
        }
        if (args['remark'] !== undefined) {
          await this.updateContactRemark(targetId, JsonFieldReader.str(args, 'remark'));
        }
        if (args['group_ids'] !== undefined) {
          await this.updateContactGroups(targetId, JsonFieldReader.strList(args, 'group_ids'));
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
          const found: Array<ContactUser> = await this.searchRemoteDirectory(kw);
          const kwLower: string = kw.toLowerCase();
          const exactMatches: Array<ContactUser> = [];
          for (let i: number = 0; i < found.length; i++) {
            const c = found[i];
            if (
              c.userId.toLowerCase() === kwLower ||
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
        if (this.snapshot.session !== null && targetId === this.snapshot.session.userId) {
          return JSON.stringify({ ok: false, error: 'Cannot send a contact request to yourself.' });
        }
        const friends: Array<ContactUser> = this.snapshot.directory.friends;
        for (let i: number = 0; i < friends.length; i++) {
          if (friends[i].userId === targetId) {
            return JSON.stringify({ ok: false, error: 'User is already in your contacts.' });
          }
        }
        await this.sendFriendRequest(targetId, JsonFieldReader.str(args, 'greeting'));
        return JSON.stringify({ ok: true, action: act, targetUserId: targetId });
      } else {
        let reqId: string = JsonFieldReader.str(args, 'request_id').trim();
        if (reqId.length === 0) {
          const fromUserId: string = JsonFieldReader.str(args, 'from_user_id').trim();
          const reqs: Array<FriendRequestItem> = this.snapshot.directory.friendRequests;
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
        await this.respondFriendRequest(reqId, act === 'accept');
        return JSON.stringify({ ok: true, action: act, requestId: reqId });
      }
    }
    if (toolId === 'update_my_profile') {
      const cur: UserProfile | null = this.snapshot.profile;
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
      const ok: boolean = await this.updateUserProfile(nick, email, phone, sig);
      return JSON.stringify({ ok: ok });
    }
    if (toolId === 'call_contact') {
      const targetId: string = JsonFieldReader.str(args, 'target_user_id').trim();
      if (targetId.length === 0) {
        return JSON.stringify({ ok: false, error: 'target_user_id is required' });
      }
      const friends: Array<ContactUser> = this.snapshot.directory.friends;
      for (let i: number = 0; i < friends.length; i++) {
        if (friends[i].userId === targetId && friends[i].isBlocked === true) {
          return JSON.stringify({ ok: false, error: AppStrings.get('tool_err_call_blocked_contact') });
        }
      }
      const mediaRaw: string = JsonFieldReader.str(args, 'media_type', 'video').trim().toLowerCase();
      if (this.snapshot.inMeeting) {
        const invited: boolean = await this.inviteContactToCurrentMeeting(targetId, mediaRaw);
        return JSON.stringify({
          ok: invited,
          mode: 'meeting_invite',
          mediaType: mediaRaw === 'audio' ? 'audio' : 'video',
          targetUserId: targetId
        });
      }
      const callType: CallType = mediaRaw === 'audio' ? CallType.AUDIO : CallType.VIDEO;
      const rawDisplay: string = JsonFieldReader.str(args, 'display_name').trim();
      const resolvedName: string = rawDisplay.length > 0
        ? rawDisplay
        : (this.resolveDirectoryDisplayName(targetId) || targetId);
      const started: boolean = await this.startDirectCall(targetId, resolvedName, callType);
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
