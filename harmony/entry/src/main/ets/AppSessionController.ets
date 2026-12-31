// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { bundleManager, common, Want } from '@kit.AbilityKit';
import { BusinessError, deviceInfo } from '@kit.BasicServicesKit';
import { cryptoFramework } from '@kit.CryptoArchitectureKit';
import { window } from '@kit.ArkUI';
import { preferences } from '@kit.ArkData';
import { JSON, util } from '@kit.ArkTS';
import { fileIo as fs } from '@kit.CoreFileKit';
import { i18n } from '@kit.LocalizationKit';
import { notificationManager } from '@kit.NotificationKit';
import BuildProfile from 'BuildProfile';
import {
  APP_LANGUAGE_STORAGE_KEY,
  ActiveSessionInfo,
  AiAgentProfile,
  AiCaptionDisplayMode,
  AiChatMode,
  AiKeyEndpointMismatch,
  AiSecretStoragePolicy,
  AppearanceMode,
  AppLanguage,
  AppLocale,
  AppStrings,
  AppUpdateUiState,
  AuthSession,
  isGuestAuthSession,
  isLocalOnlyGuestAuthSession,
  CallPhase,
  CallSession,
  CallType,
  CohavoraLazyDataSource,
  ContactDirectorySnapshot,
  ContactPresenceSnapshot,
  ContactUser,
  CopilotContextChipKind,
  CopilotFollowupUi,
  CopilotConversationUiState,
  CopilotImageAttachment,
  CopilotMessageUi,
  CopilotProbeResultUi,
  CopilotSlashCommand,
  FrameTraceApplyResult,
  FrameTraceSnapshotUi,
  FriendRequestItem,
  GroupInfo,
  IncomingCallBannerState,
  MediaIntentOutcome,
  MeetingDisconnectNotice,
  MeetingOrientationPolicy,
  MeetingRecordItem,
  MeetingScheduleCatalog,
  MeetingUiState,
  MeetingWindowOrientationMode,
  OrgDepartment,
  OrgMember,
  OrgTreeLazyModel,
  ParticipantRole,
  ParticipantUiState,
  QosMetricsSnapshot,
  RefreshTokenResult,
  RemoteControlSessionState,
  SavedMeetingMinutesItem,
  ScheduledMeetingItem,
  UserProfile,
  UserSettings,
  clampPanelOpacityDelta,
  panelOpacityDeltaFromPercent,
  panelOpacityPercentFromDelta,
  VideoEncoderMode,
  VoiceInputTarget,
  VoiceInputUiState,
  WorkspaceMode,
  workspaceModeToNativeCode,
  copyUserSettings,
  createDefaultUserSettings,
  createEmptyMeetingCatalog,
  createEmptyOrgTree,
  createIdleAppUpdateUiState,
  createIdleCopilotConversationState,
  createIdleVoiceInputState,
  frameTraceModeWireName,
  createInitialMeetingUiState,
  isScheduledMeetingE2eeEnabled,
  parseCallTypeWire
} from 'core_model';
import {
  BusinessNativeBridge,
  CohavoraLogger,
  KernelCapabilitySummary,
  KernelInfoProvider,
  KernelNativeBridge,
  KernelTrackSource,
  KernelVideoEncoderPreference,
  NativeE2eeStatus,
  NativeXComponentMetrics
} from 'core_kernel';
import { CohavoraTheme } from 'core_designsystem';
import {
  AccountScope,
  AiSecretStore,
  AiSessionHistoryStore,
  AppSettingsStore,
  ContactSnapshotCache,
  CredentialStore,
  LoginPrefs,
  ScopedContactsCacheEntry
} from 'core_storage';
import {
  AgentTokenResult,
  AuthRequestPolicy,
  CredentialRejection,
  CredentialRejectionV2,
  EventStreamConnectionState,
  HttpApiResult,
  InviteKeySignal,
  JsonFieldReader,
  LiveKitJoinCredentials,
  MeetingCatalogCoordinatorBridge,
  MeetingNetworkBoostController,
  OpenMeetingEndpoints,
  OpenMeetingHttpClient,
  OpenMeetingJsonParsers,
  ServiceEndpointEvaluation,
  ServiceEndpointPolicy,
  SessionRecoveryAction,
  TokenRefreshOutcome,
  TokenRefreshStatus,
  UserEventStreamClient,
  UserStreamEvent,
  UserStreamEventKind
} from 'core_network';
import {
  AggregateXComponentRenderStats,
  AssistantHostExecutor,
  AssistantMediaDeviceSummary,
  AudioDenoiseModeUi,
  CrashEvidenceStore,
  DiagnosticsSupport,
  FrameTraceSnapshotParser,
  MediaEffectsController,
  MeetingRoomEngine,
  ModerationCommandType,
  OhosFileExporter,
  StructuredMeetingMinutes,
  VideoEffectConfigUi,
  VirtualBackgroundModeUi,
  createDefaultVideoEffectConfig,
  getAggregateBoundXComponentRenderStats,
  parseVirtualBackgroundModeWire,
  resolveSharePresetOptions
} from 'core_media';
import {
  ShareProtectionOptions,
  copyShareProtectionOptions,
  createDefaultShareProtectionOptions
} from 'feature_share';
import { ContactsCallbacks } from 'feature_contacts';
import {
  ChannelHostBridgeCallbacks,
  ChannelWorkspaceController
} from 'feature_channel';
import {
  HomeCallbacks, ScheduledMeetingChanges, scheduleItemKey, scheduleItemSameContent, historyRecordKey, historyRecordSameContent
} from 'feature_home';
import { AuthBiometricHelper, BiometricTokenResult, LoginCallbacks } from 'feature_auth';
import {
  AiSettingsProfileScope,
  AiSettingsSubTab,
  SettingsCallbacks,
  SettingsNavRequest,
  SettingsPage,
  SettingsShareProtectionConfig,
  createIdleCopilotProbeResult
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
import { PipAndSubWindowController, PipOverlayState, PipVideoTarget } from './PipAndSubWindowController';
import { PushRegistrationStore, PushWakeSignal } from './PushRegistrationStore';
import { ScreenShareFloatingController } from './ScreenShareFloatingController';
import { CallStatePatch, CallVoipCoordinator, CallVoipHost } from './coordinators/CallVoipCoordinator';
import {
  ContactsDirectoryCoordinator,
  ContactsDirectoryHost,
  ContactsDirectoryPatch
} from './coordinators/ContactsDirectoryCoordinator';
import {
  CopilotSessionCoordinator,
  CopilotSessionHost,
  CopilotStatePatch
} from './coordinators/CopilotSessionCoordinator';
import { buildHarmonyUiGroundingLabelsJson } from './coordinators/HarmonyUiGroundingLabels';

const LOG_TAG: string = 'AppSessionController';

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
  biometricLoginMode: number;
  shouldAutoPromptBiometric: boolean;
  shouldHideUnprotectedResume: boolean;
  showBiometricCardOnly: boolean;
  biometricEnrollPromptVisible: boolean;
  biometricToggleBusy: boolean;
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
  statusBannerNonce: number;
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
  activeSessions: Array<ActiveSessionInfo>;
  activeSessionsLoading: boolean;
  revokingSessionId: string;
  viewportPageSyncPage: number;
  viewportPageSyncPageSize: number;
  viewportPageSyncLayoutMode: string;
  viewportPageSyncNonce: number;
  externalJoinPrefillCode: string;
  externalJoinPrefillNonce: number;
  activeWorkspaceMode: WorkspaceMode;
  workspaceModeRestartPending: boolean;
  workspaceRestartError: string;
  workspaceRestartBusy: boolean;
  channelSettingsOverlayVisible: boolean;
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
  biometricLoginMode?: number;
  shouldAutoPromptBiometric?: boolean;
  shouldHideUnprotectedResume?: boolean;
  showBiometricCardOnly?: boolean;
  biometricEnrollPromptVisible?: boolean;
  biometricToggleBusy?: boolean;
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
  statusBannerNonce?: number;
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
  activeSessions?: Array<ActiveSessionInfo>;
  activeSessionsLoading?: boolean;
  revokingSessionId?: string;
  viewportPageSyncPage?: number;
  viewportPageSyncPageSize?: number;
  viewportPageSyncLayoutMode?: string;
  viewportPageSyncNonce?: number;
  externalJoinPrefillCode?: string;
  externalJoinPrefillNonce?: number;
  activeWorkspaceMode?: WorkspaceMode;
  workspaceModeRestartPending?: boolean;
  workspaceRestartError?: string;
  workspaceRestartBusy?: boolean;
  channelSettingsOverlayVisible?: boolean;
}

export class AppSessionController
  implements EntryHostListener, AssistantHostExecutor, ContactsDirectoryHost, CallVoipHost, CopilotSessionHost {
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
  private pendingSettings: UserSettings | null = null;
  private confirmedSettings: UserSettings | null = null;
  private readonly aiSecretStore: AiSecretStore;
  private readonly aiHistoryStore: AiSessionHistoryStore;
  private readonly credentialStore: CredentialStore;
  private readonly contactsCache: ContactSnapshotCache;
  private readonly httpClient: OpenMeetingHttpClient;
  private readonly eventStream: UserEventStreamClient = new UserEventStreamClient();
  private readonly meetingEngine: MeetingRoomEngine;
  private readonly ringtonePlayer: CallRingtonePlayer;
  private readonly callNotification: CallNotificationController;
  private readonly continuousTask: MeetingContinuousTask;
  private readonly pipAndSubWindow: PipAndSubWindowController;
  private readonly pushStore: PushRegistrationStore;
  private readonly shareFloatingController: ScreenShareFloatingController;
  private annotationRequestRevision: number = 0;
  private readonly updateController: OhosUpdateController = new OhosUpdateController();
  private readonly networkBoost: MeetingNetworkBoostController = new MeetingNetworkBoostController();
  private readonly automationHost: AutomationWsHost = new AutomationWsHost();

  private readonly contactsCoord: ContactsDirectoryCoordinator;
  private readonly callCoord: CallVoipCoordinator;
  private readonly copilotCoord: CopilotSessionCoordinator;
  public readonly channelWorkspaceController: ChannelWorkspaceController;
  private readonly frozenActiveWorkspaceMode: WorkspaceMode;
  private cachedChannelHostCallbacks: ChannelHostBridgeCallbacks | null = null;

  private lastMicTaskMuted: boolean = false;
  private lastShareTaskActive: boolean = false;
  private meetingVoiceOnlyMode: boolean = false;
  private meetingJoinOpGen: number = 0;
  private channelTaskUpdate: Promise<void> = Promise.resolve();
  private channelTaskRevision: number = 0;
  private pendingAdmissionMeetingId: string = '';
  private activeMeetingIsDirectLiveKit: boolean = false;
  private lastMeetingPipBindingSig: string = '';
  private catalogGeneration: number = 0;
  private catalogCoordinator: MeetingCatalogCoordinatorBridge | null = null;

  public readonly scheduleDataSource: CohavoraLazyDataSource<ScheduledMeetingItem> =
    new CohavoraLazyDataSource<ScheduledMeetingItem>();
  public readonly historyDataSource: CohavoraLazyDataSource<MeetingRecordItem> =
    new CohavoraLazyDataSource<MeetingRecordItem>();
  public readonly contactsDataSource: CohavoraLazyDataSource<ContactUser>;
  public readonly friendRequestsDataSource: CohavoraLazyDataSource<FriendRequestItem>;
  public readonly starredDataSource: CohavoraLazyDataSource<ContactUser>;
  public readonly orgTreeModel: OrgTreeLazyModel;

  private snapshot: SessionUiSnapshot;
  private listeners: Array<(snap: SessionUiSnapshot) => void> = [];
  private snapshotBatchDepth: number = 0;
  private snapshotBatchDirty: boolean = false;
  private settingsBackHandler: (() => boolean) | null = null;
  private appInForeground: boolean = true;
  private isColdStartLogin: boolean = true;
  private exitedFromError: boolean = false;
  private biometricPromptActive: boolean = false;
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
  private pendingExternalJoinMeetingId: string = '';
  private returnToMeetingFromSettings: boolean = false;
  private notificationPromptAttempted: boolean = false;
  private lastSyncedActiveShareParticipantId: string = '';
  private lastSyncedActiveShareTrackSid: string = '';
  private lastSyncedLocalIdentity: string = '';
  private lastSyncedMicEnabled: boolean = false;
  private lastSyncedInMeeting: boolean = false;
  private lastSyncedReconnecting: boolean = false;
  private lastSyncedHostIdentity: string = '';
  private lastSyncedLocalRole: ParticipantRole = ParticipantRole.ATTENDEE;
  private lastSyncedE2eeRecoveryNeeded: boolean = false;
  private cachedAccountScope: AccountScope | null = null;
  private pendingSinceSeq: number = 0;
  private lastFlushedSinceSeq: number = 0;
  private sinceSeqFlushTimerId: number = -1;
  private hostRefreshTimerId: number = -1;
  private hostRefreshGeneration: number = 0;
  private inFlightRefreshPromise: Promise<TokenRefreshOutcome> | null = null;
  private proactiveRefreshTimerId: number = -1;
  private runtimeVersionName: string = DEFAULT_APP_VERSION_NAME;
  private runtimeVersionCode: number = DEFAULT_APP_VERSION_CODE;

  private viewportLayoutModeName: string = 'speaker';
  private viewportPageIndex: number = 0;
  private viewportPageSize: number = 9;
  private lastAutomationCamEnabled: boolean = false;
  private lastAutomationE2eeEnabled: boolean = false;
  private lastAutomationE2eeStatus: string = '';

  private cachedLoginCallbacks: LoginCallbacks | null = null;
  private cachedHomeCallbacks: HomeCallbacks | null = null;
  private cachedContactsCallbacks: ContactsCallbacks | null = null;
  private wsCaBundleGeneration: number = 0;

  private constructor(context: common.UIAbilityContext) {
    this.context = context;
    const opts: preferences.Options = { name: ENTRY_PREFS_NAME };
    this.hostPrefs = preferences.getPreferencesSync(context, opts);
    this.settingsStore = AppSettingsStore.getShared(context);
    this.aiSecretStore = AiSecretStore.getShared(context);
    this.aiHistoryStore = AiSessionHistoryStore.getShared(context);
    this.credentialStore = new CredentialStore(context);
    this.contactsCache = new ContactSnapshotCache(context);

    this.ensureLoggerNativeReady();

    this.httpClient = new OpenMeetingHttpClient(
      (authRev: number) => {
        if (authRev === this.httpClient.currentAuthRevision()) {
          this.handleSessionRevoked(AppStrings.get('auth_token_expired')).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'http.tokenExpiredRevoke', err);
          });
        }
      },
      (authRev: number, rejection: CredentialRejection) => {
        if (authRev === this.httpClient.currentAuthRevision()) {
          this.handleSessionRevoked(String(rejection)).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'http.credRejectedRevoke', err);
          });
        }
      }
    );
    this.httpClient.setTokenRefreshHandler((failedToken: string) => {
      return this.refreshAccessTokenSingleFlight(failedToken);
    });
    this.httpClient.setCredentialRejectedV2Handler((authRev: number, rejectionV2: CredentialRejectionV2) => {
      this.handleCredentialRejectedV2(authRev, rejectionV2);
    });

    this.meetingEngine = new MeetingRoomEngine(context);
    this.ringtonePlayer = new CallRingtonePlayer(context);
    this.callNotification = new CallNotificationController(context);
    this.continuousTask = new MeetingContinuousTask(context);
    this.pipAndSubWindow = new PipAndSubWindowController(context);
    this.pushStore = new PushRegistrationStore(context);
    this.shareFloatingController = new ScreenShareFloatingController(context);

    this.contactsCoord = new ContactsDirectoryCoordinator(
      this.httpClient,
      this.eventStream,
      this.contactsCache,
      this
    );
    this.contactsDataSource = this.contactsCoord.contactsDataSource;
    this.friendRequestsDataSource = this.contactsCoord.friendRequestsDataSource;
    this.starredDataSource = this.contactsCoord.starredDataSource;
    this.orgTreeModel = this.contactsCoord.orgTreeModel;

    this.callCoord = new CallVoipCoordinator(
      this.httpClient,
      this.eventStream,
      this.meetingEngine,
      this.ringtonePlayer,
      this.callNotification,
      this.continuousTask,
      this.pushStore,
      this.networkBoost,
      this.credentialStore,
      this
    );

    this.copilotCoord = new CopilotSessionCoordinator(
      context,
      this.aiSecretStore,
      this.aiHistoryStore,
      this.httpClient,
      this.meetingEngine,
      this
    );
    this.channelWorkspaceController = new ChannelWorkspaceController(
      this.httpClient,
      this.eventStream,
      this.meetingEngine,
      this.settingsStore
    );

    const initialSettings: UserSettings = this.settingsStore.load();
    this.frozenActiveWorkspaceMode = initialSettings.workspaceMode;
    CohavoraTheme.setToneResolver((userTone: number, tonePolicy: number, bgRgb: number, meanLuma: number): number => {
      return KernelNativeBridge.resolveEffectiveTone(userTone, tonePolicy, bgRgb, meanLuma);
    });
    MeetingDisconnectNotice.setNativeKindResolver((rawReasonCode: number, rawMessage: string): string => {
      const classified = BusinessNativeBridge.moderationClassifyDisconnect(rawReasonCode, rawMessage);
      return classified !== null ? classified.kind : '';
    });
    const initialShare: ShareProtectionOptions = this.loadShareOptions();
    try {
      const bInfo = bundleManager.getBundleInfoForSelfSync(bundleManager.BundleFlag.GET_BUNDLE_INFO_DEFAULT);
      if (bInfo.versionName && bInfo.versionName.length > 0) {
        this.runtimeVersionName = bInfo.versionName;
      }
      if (bInfo.versionCode > 0) {
        this.runtimeVersionCode = bInfo.versionCode;
      }
    } catch (bErr) {
      CohavoraLogger.debug(LOG_TAG, 'bundleInfo.init', CohavoraLogger.formatSafeError(bErr as Object));
    }

    this.snapshot = {
      initialized: false,
      session: null,
      profile: null,
      savedAccount: String(this.hostPrefs.getSync(KEY_SAVED_ACCOUNT, '')),
      hasSavedToken: false,
      biometricAvailable: false,
      biometricProtected: false,
      biometricLoginMode: 0,
      shouldAutoPromptBiometric: false,
      shouldHideUnprotectedResume: false,
      showBiometricCardOnly: false,
      biometricEnrollPromptVisible: false,
      biometricToggleBusy: false,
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
      statusBannerNonce: 0,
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
      savedMinutesList: [],
      openMinutesHistorySignal: 0,
      activeSessions: [],
      activeSessionsLoading: false,
      revokingSessionId: '',
      viewportPageSyncPage: 0,
      viewportPageSyncPageSize: 0,
      viewportPageSyncLayoutMode: '',
      viewportPageSyncNonce: 0,
      externalJoinPrefillCode: '',
      externalJoinPrefillNonce: 0,
      activeWorkspaceMode: this.frozenActiveWorkspaceMode,
      workspaceModeRestartPending: false,
      workspaceRestartError: '',
      workspaceRestartBusy: false,
      channelSettingsOverlayVisible: false
    };
    this.snapshot.savedMinutesList = this.copilotCoord.loadInitialSavedMinutes();
    this.eventStream.setRecoverableAccessExpiredHandler((failedToken: string) => {
      return this.refreshAccessTokenSingleFlight(failedToken);
    });

    const fgVal: boolean | undefined = AppStorage.get<boolean>(COHAVORA_APP_FOREGROUND_KEY);
    this.appInForeground = fgVal !== undefined ? fgVal : true;

    this.pushStore.onWakeSignal = (signal: PushWakeSignal) => {
      this.callCoord.handlePushWakeSignal(signal).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'pushWakeSignal', err);
      });
    };
    this.callCoord.bindCallDeclineReceiver();
    this.wireEngineCallbacks();
    this.callCoord.wireVoipUiEvents();
    this.copilotCoord.bindListeners();
    this.copilotCoord.loadInitialSavedMinutesAsync().then((loaded: Array<SavedMeetingMinutesItem>) => {
      if (loaded.length > 0 || this.snapshot.savedMinutesList.length > 0) {
        this.patchCopilotState({ savedMinutesList: loaded });
      }
    }).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'loadInitialSavedMinutesAsync', err);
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
      return this.contactsCoord.resolveDirectoryDisplayName(identity);
    });
    this.meetingEngine.setPreLeaveTranscriptHook((snap: MeetingUiState) => {
      this.copilotCoord.autoSaveMeetingMinutesIfEnabled(snap);
    });
    EntryRuntimeBridge.setHostListener(this);
  }

  private ensureLoggerNativeReady(): void {
    if (CohavoraLogger.isNativeReady()) {
      return;
    }
    try {
      if (KernelNativeBridge.ensureRuntimeInitialized() > 0) {
        CohavoraLogger.setNativeReady(true);
      }
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'ensureLoggerNativeReady', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  private buildDefaultAiProfileName(useZh: boolean, scope: AiSettingsProfileScope, index: number): string {
    if (scope === 'chat') {
      return useZh ? `配置 ${index}` : `Profile ${index}`;
    }
    return useZh ? `语音配置 ${index}` : `Speech Profile ${index}`;
  }

  private buildCopilotQuickPromptHints(useZh: boolean, inMeeting: boolean): Array<string> {
    if (inMeeting) {
      return useZh
        ? ['总结刚才讨论的重点与待办', '检查当前会议网络与音视频状态', '列出参会人员与未静音成员']
        : ['Summarize recent discussion and action items', 'Diagnose current meeting network and media', 'List participants and active microphones'];
    }
    return useZh
      ? ['查看我接下来的预约会议', '帮我查找联系人并拨打视频通话', '检查入会默认音视频与字幕偏好']
      : ['Show my upcoming scheduled meetings', 'Find a contact and start a video call', 'Check my default join media preferences'];
  }

  private wireEngineCallbacks(): void {
    this.meetingEngine.addStateListener((mState: MeetingUiState) => {
      if (
        this.callCoord.handleEngineStateForDirectCall(
          mState,
          this.lastSyncedScreenShareEnabled,
          this.lastSyncedActiveShareParticipantId,
          (enabled: boolean, participantId: string) => {
            this.lastSyncedScreenShareEnabled = enabled;
            this.lastSyncedActiveShareParticipantId = participantId;
          }
        )
      ) {
        return;
      }

      if (this.frozenActiveWorkspaceMode === WorkspaceMode.CHANNEL) {
        this.patchSnapshot({ meetingState: mState });
        return;
      }

      const nextInMeeting: boolean = mState.meetingId.length > 0 && this.callCoord.getActiveCallId().length === 0;
      this.copilotCoord.handleChatActivityForAutoMinutes(mState, nextInMeeting);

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
        mState.reconnecting !== prevReconnecting ||
        mState.hostIdentity !== this.lastSyncedHostIdentity ||
        mState.localRole !== this.lastSyncedLocalRole ||
        mState.e2eeRecoveryNeeded !== this.lastSyncedE2eeRecoveryNeeded;

      if (!changed) {
        if (nextInMeeting && mState.connected) {
          const pipSig: string = this.computeMeetingPipBindingSignature(mState);
          if (!this.pipAndSubWindow.isPipActiveOrPending() && pipSig === this.lastMeetingPipBindingSig) {
            return;
          }
          this.lastMeetingPipBindingSig = pipSig;
          const pipTarget: PipVideoTarget | null =
            this.resolveMeetingPipTargetFromState(mState, this.snapshot.settings);
          this.pipAndSubWindow.setOverlayState(
            this.resolveMeetingPipOverlayFromState(mState, pipTarget)
          );
          this.pipAndSubWindow.setVideoTarget(pipTarget);
        }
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
      this.lastSyncedHostIdentity = mState.hostIdentity;
      this.lastSyncedLocalRole = mState.localRole;
      this.lastSyncedE2eeRecoveryNeeded = mState.e2eeRecoveryNeeded;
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
        activeRoute: consumeShareNonce > 0 ? AppSecondaryRoute.NONE : undefined,
        shareAutoLaunchNonce: consumeShareNonce > 0 ? consumeShareNonce : undefined
      });
      this.syncMeetingAndCallPlatformState();

      if (nextInMeeting !== prevInMeeting || mState.connected !== prevConnected) {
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

    this.meetingEngine.setDisconnectNoticeListener((reasonCode: string, message: string) => {
      if (this.channelWorkspaceController.isVoiceActiveOrConnecting()) {
        // The engine's terminal state notification retires the owning channel.
        this.patchSnapshot({ disconnectNoticeMessage: message });
        return;
      }
      if (this.snapshot.inMeeting || this.callCoord.getActiveCallId().length > 0) {
        const currentMeetingId: string = this.snapshot.meetingState.meetingId.length > 0
          ? this.snapshot.meetingState.meetingId
          : (this.meetingEngine.getState().meetingId.length > 0
            ? this.meetingEngine.getState().meetingId
            : (this.snapshot.callSession !== null ? this.snapshot.callSession.roomName : ''));
        const currentSession: AuthSession | null = this.snapshot.session;
        const wasDirectLiveKit: boolean = this.activeMeetingIsDirectLiveKit;
        this.activeMeetingIsDirectLiveKit = false;
        if (
          !wasDirectLiveKit &&
          MeetingDisconnectNotice.shouldSendBestEffortLeave(
            MeetingDisconnectNotice.classify(0, reasonCode || '')
          )
        ) {
          this.notifyLeaveMeetingBestEffort(currentSession, currentMeetingId);
        }
        const endedCallId: string = this.callCoord.handleEngineDisconnectForCall();
        this.networkBoost.deactivate();
        this.meetingVoiceOnlyMode = false;
        this.lastMeetingPipBindingSig = '';
        this.pipAndSubWindow.setOverlayState(null);
        this.pipAndSubWindow.setVideoTarget(null);
        ++this.annotationRequestRevision;
        this.pipAndSubWindow.cleanupAll().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'disconnect.cleanupPip', err);
        });
        this.shareFloatingController.hide().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'disconnect.hideShareBar', err);
        });
        this.continuousTask.stop().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'disconnect.stopTask', err);
        });
        this.viewportPageIndex = 0;
        this.patchSnapshot({
          inMeeting: false,
          pipActive: false,
          landscapeShareRequested: false,
          callSession: endedCallId.length > 0 ? null : this.snapshot.callSession,
          callRoomHandle: endedCallId.length > 0 ? 0 : this.snapshot.callRoomHandle,
          activeRoute: AppSecondaryRoute.NONE,
          activeTab: 'home',
          disconnectNoticeMessage: message,
          viewportPageSyncPage: 0,
          viewportPageSyncPageSize: 0,
          viewportPageSyncLayoutMode: '',
          viewportPageSyncNonce: 0
        });
        if (this.meetingEngine.getRoomHandle() > 0) {
          this.meetingEngine.leaveMeeting('disconnected').catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'disconnect.leaveMeeting', err);
          });
        }
        this.stopMeetingHostRefresh();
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
          this.pushStore.syncToServer(this.httpClient, s.userId, s.serverBaseUrl).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'eventStream.syncPush', err);
          });
        }
      } else if (
        connState === EventStreamConnectionState.DISCONNECTED ||
        connState === EventStreamConnectionState.RECONNECTING
      ) {
        this.flushPendingSinceSeq().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'eventStream.flushSinceSeq', err);
        });
      }
    });

    this.updateController.setCanInstallPredicate(() => {
      return !this.snapshot.meetingState.connected && this.snapshot.callSession === null;
    });
    this.updateController.addListener((uState: AppUpdateUiState) => {
      this.patchSnapshot({ updateState: uState });
    });

    this.pipAndSubWindow.onPipMicToggle = () => {
      this.meetingEngine.toggleMicrophone(true).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'pip.micToggle', err);
      });
    };
    this.pipAndSubWindow.onPipCameraSwitch = () => {
      this.meetingEngine.toggleCamera(true).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'pip.camToggle', err);
      });
    };
    this.pipAndSubWindow.onPipHangup = () => {
      if (this.callCoord.getActiveCallId().length > 0) {
        this.hangupCall().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'pip.hangupCall', err);
        });
      } else {
        this.leaveOrEndMeeting(false).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'pip.leaveMeeting', err);
        });
      }
    };
    this.pipAndSubWindow.onPipActiveChanged = (active: boolean) => {
      if (this.snapshot.pipActive !== active) {
        this.patchSnapshot({ pipActive: active });
      }
    };
    this.continuousTask.onToggleMute = () => {
      if (this.channelWorkspaceController.isVoiceActiveOrConnecting()) {
        this.channelWorkspaceController.toggleSelfMicMute().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'task.channelMute', err);
        });
        return;
      }
      this.meetingEngine.toggleMicrophone(true).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'task.micToggle', err);
      });
    };
    this.continuousTask.onAnswer = () => {
      if (this.snapshot.incomingBanner !== null && this.snapshot.incomingBanner.callId.length > 0) {
        this.acceptIncomingCall(this.snapshot.incomingBanner.callId).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'task.answer', err);
        });
      }
    };
    this.continuousTask.onHangup = () => {
      if (this.callCoord.getActiveCallId().length > 0) {
        this.hangupCall().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'task.hangupCall', err);
        });
      } else if (this.channelWorkspaceController.isVoiceActiveOrConnecting()) {
        this.channelWorkspaceController.leaveActiveVoice().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'task.leaveChannel', err);
        });
      } else if (this.snapshot.inMeeting) {
        this.leaveOrEndMeeting(false).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'task.leaveMeeting', err);
        });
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

  public setMeetingVoiceOnlyMode(voiceOnly: boolean): void {
    if (this.meetingVoiceOnlyMode === voiceOnly) {
      return;
    }
    this.meetingVoiceOnlyMode = voiceOnly;
    this.syncMeetingAndCallPlatformState();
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
      this.copilotCoord.clearCallerBeforeAiSettings();
      this.returnToMeetingFromSettings = false;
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

  public openMeetingSettings(): void {
    this.selectTab('settings');
    this.returnToMeetingFromSettings = this.snapshot.inMeeting;
  }

  public consumeSettingsNavRequest(): void {
    if (this.snapshot.settingsNavRequest !== null) {
      this.patchSnapshot({ settingsNavRequest: null });
    }
  }

  public consumeWirelessShareLaunch(nonce: number): void {
    if (this.snapshot.shareAutoLaunchNonce === nonce) {
      this.patchSnapshot({ shareAutoLaunchNonce: 0 });
    }
  }

  public openSecondaryRoute(route: AppSecondaryRoute): void {
    if (route !== AppSecondaryRoute.NONE) {
      this.meetingEngine.setRemoteControlViewVisible(false);
    }
    this.meetingEngine.setWhiteboardViewportActive(route === AppSecondaryRoute.WHITEBOARD);
    this.patchSnapshot({ activeRoute: route });
  }

  public dismissSecondaryRoute(): void {
    this.meetingEngine.setRemoteControlViewVisible(false);
    this.meetingEngine.setWhiteboardViewportActive(false);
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
    this.syncMeetingAndCallPlatformState();
    this.pipAndSubWindow.startManualPip().catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'requestManualPip', err);
    });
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
    this.ensureLoggerNativeReady();

    try {
      if (this.hostPrefs.hasSync(KEY_LOCAL_E2EE_KEY)) {
        this.hostPrefs.deleteSync(KEY_LOCAL_E2EE_KEY);
        await this.hostPrefs.flush();
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'bootstrap.clearHostE2eeKey', err as Object);
    }
    const settings: UserSettings = this.settingsStore.load();
    await this.ensureCustomThemeRestoredAsync(settings.visualEffectMode, false);
    if (settings.visualEffectMode === 'custom' && !CohavoraTheme.hasCustomThemeLoaded()) {
      settings.visualEffectMode = 'off';
    }
    await this.copilotCoord.preloadProfileSecrets(settings);
    this.runSnapshotBatch(() => {
      this.patchSnapshot({ settings: settings });
      this.applySettingsSideEffects(settings);
      this.httpClient.configureEndpoint(settings.serverUrl, settings.allowHttpCleartext);
      this.copilotCoord.syncSecretAndEngineSettings(settings);
      this.copilotCoord.loadAiHistoryForCurrentAccount();
    });

    try {
      const loginPrefs: LoginPrefs = this.credentialStore.getLoginPrefs();
      const bioAvailable: boolean = AuthBiometricHelper.isDeviceBiometricReady();
      let bioProtected: boolean = this.credentialStore.isBiometricProtected();
      let lockedByUser: boolean = this.credentialStore.isLockedByUser();
      const saved: AuthSession | null = bioProtected ? null : await this.credentialStore.loadActiveSession();
      let hasValidSaved: boolean = bioProtected
        ? await this.credentialStore.hasSavedSessionAvailable()
        : (saved !== null && !this.credentialStore.isSessionExpired(saved));
      let decision = BusinessNativeBridge.biometricPolicyEvaluate({
        hasSavedToken: hasValidSaved,
        biometricProtected: bioProtected,
        deviceBiometricReady: bioAvailable,
        lockedByUser: lockedByUser,
        exitedFromError: this.exitedFromError,
        rememberAccount: loginPrefs.rememberAccount,
        enrollPromptDismissed: false,
        isGuest: false,
        isColdStart: true,
        biometricPromptActive: this.biometricPromptActive
      });
      let bootstrapInfo: string = '';
      if (decision.shouldInvalidateBiometricBinding) {
        await this.credentialStore.clearActiveSession();
        bioProtected = false;
        lockedByUser = false;
        hasValidSaved = false;
        bootstrapInfo = EntryStrings.biometricInvalidatedBanner();
        decision = BusinessNativeBridge.biometricPolicyEvaluate({
          hasSavedToken: false,
          biometricProtected: false,
          deviceBiometricReady: bioAvailable,
          lockedByUser: false,
          exitedFromError: this.exitedFromError,
          rememberAccount: loginPrefs.rememberAccount,
          enrollPromptDismissed: false,
          isGuest: false,
          isColdStart: true,
          biometricPromptActive: this.biometricPromptActive
        });
      }
      const restoreDecision: number = BusinessNativeBridge.accountEvaluateSavedSession(
        loginPrefs.rememberAccount,
        hasValidSaved && !bioProtected,
        true,
        loginPrefs.autoLogin
      );
      const savedAcc: string = saved !== null && saved.account !== undefined ? saved.account.trim() : '';
      const resolvedSavedAcc: string = loginPrefs.rememberAccount
        ? (savedAcc.length > 0
            ? savedAcc
            : (loginPrefs.lastAccount.length > 0
                ? loginPrefs.lastAccount
                : (this.snapshot.savedAccount.length > 0
                    ? this.snapshot.savedAccount
                    : (saved !== null ? saved.userId : ''))))
        : '';
      this.patchSnapshot({
        hasSavedToken: hasValidSaved,
        biometricAvailable: bioAvailable,
        biometricProtected: bioProtected && hasValidSaved,
        biometricLoginMode: decision.loginMode,
        shouldAutoPromptBiometric: decision.shouldAutoPromptBiometric,
        shouldHideUnprotectedResume: decision.shouldHideUnprotectedResume,
        showBiometricCardOnly: decision.showPasswordFormAndBiometricCardOnly,
        rememberAccount: loginPrefs.rememberAccount,
        autoLogin: loginPrefs.autoLogin,
        savedAccount: resolvedSavedAcc,
        authInfo: bootstrapInfo
      });
      if (decision.loginMode === 1 && restoreDecision === 2 && hasValidSaved && saved !== null) {
        await this.completeAuthenticatedLogin(saved, false, false);
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'bootstrap.sessionRestore', err as Object);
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
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'saveShareOptions', err as Object);
    }
  }

  public runSnapshotBatch(fn: () => void): void {
    this.snapshotBatchDepth += 1;
    try {
      fn();
    } finally {
      this.snapshotBatchDepth -= 1;
      if (this.snapshotBatchDepth === 0 && this.snapshotBatchDirty) {
        this.snapshotBatchDirty = false;
        this.emitSnapshot();
      }
    }
  }

  private emitSnapshot(): void {
    const snap: SessionUiSnapshot = this.snapshot;
    for (let i: number = 0; i < this.listeners.length; i++) {
      this.listeners[i](snap);
    }
  }

  private patchSnapshot(patch: SessionUiPatch): void {
    const s: SessionUiSnapshot = this.snapshot;
    const hasNewBannerText: boolean =
      patch.statusBannerText !== undefined && patch.statusBannerText.length > 0;

    const nextInitialized: boolean = patch.initialized !== undefined ? patch.initialized : s.initialized;
    const nextSession: AuthSession | null = patch.session !== undefined ? patch.session : s.session;
    const nextProfile: UserProfile | null = patch.profile !== undefined ? patch.profile : s.profile;
    const nextSavedAccount: string = patch.savedAccount !== undefined ? patch.savedAccount : s.savedAccount;
    const nextHasSavedToken: boolean = patch.hasSavedToken !== undefined ? patch.hasSavedToken : s.hasSavedToken;
    const nextBiometricAvailable: boolean = patch.biometricAvailable !== undefined ? patch.biometricAvailable : s.biometricAvailable;
    const nextBiometricProtected: boolean = patch.biometricProtected !== undefined ? patch.biometricProtected : s.biometricProtected;
    const nextBiometricLoginMode: number = patch.biometricLoginMode !== undefined ? patch.biometricLoginMode : s.biometricLoginMode;
    const nextShouldAutoPromptBiometric: boolean = patch.shouldAutoPromptBiometric !== undefined
      ? patch.shouldAutoPromptBiometric
      : s.shouldAutoPromptBiometric;
    const nextShouldHideUnprotectedResume: boolean = patch.shouldHideUnprotectedResume !== undefined
      ? patch.shouldHideUnprotectedResume
      : s.shouldHideUnprotectedResume;
    const nextShowBiometricCardOnly: boolean = patch.showBiometricCardOnly !== undefined
      ? patch.showBiometricCardOnly
      : s.showBiometricCardOnly;
    const nextBiometricEnrollPromptVisible: boolean = patch.biometricEnrollPromptVisible !== undefined
      ? patch.biometricEnrollPromptVisible
      : s.biometricEnrollPromptVisible;
    const nextBiometricToggleBusy: boolean = patch.biometricToggleBusy !== undefined
      ? patch.biometricToggleBusy
      : s.biometricToggleBusy;
    const nextRememberAccount: boolean = patch.rememberAccount !== undefined ? patch.rememberAccount : s.rememberAccount;
    const nextAutoLogin: boolean = patch.autoLogin !== undefined ? patch.autoLogin : s.autoLogin;
    const nextRegUrl: string = patch.regUrl !== undefined ? patch.regUrl : s.regUrl;
    const nextAuthBusy: boolean = patch.authBusy !== undefined ? patch.authBusy : s.authBusy;
    const nextAuthError: string = patch.authError !== undefined ? patch.authError : s.authError;
    const nextAuthInfo: string = patch.authInfo !== undefined ? patch.authInfo : s.authInfo;
    const nextSettings: UserSettings = patch.settings !== undefined ? patch.settings : s.settings;
    const nextActiveTab: string = patch.activeTab !== undefined ? patch.activeTab : s.activeTab;
    const nextActiveRoute: AppSecondaryRoute = patch.activeRoute !== undefined ? patch.activeRoute : s.activeRoute;
    const nextSettingsInSubPage: boolean = patch.settingsInSubPage !== undefined ? patch.settingsInSubPage : s.settingsInSubPage;
    const nextSettingsNavRequest: SettingsNavRequest | null = patch.settingsNavRequest !== undefined
      ? patch.settingsNavRequest
      : s.settingsNavRequest;
    const nextSettingsResetToRootNonce: number = patch.settingsResetToRootNonce !== undefined
      ? patch.settingsResetToRootNonce
      : s.settingsResetToRootNonce;
    const nextCatalog: MeetingScheduleCatalog = patch.catalog !== undefined ? patch.catalog : s.catalog;
    const nextDirectory: ContactDirectorySnapshot = patch.directory !== undefined ? patch.directory : s.directory;
    const nextPresence: ContactPresenceSnapshot = patch.presence !== undefined ? patch.presence : s.presence;
    const nextContactSearchQuery: string = patch.contactSearchQuery !== undefined ? patch.contactSearchQuery : s.contactSearchQuery;
    const nextContactsBusy: boolean = patch.contactsBusy !== undefined ? patch.contactsBusy : s.contactsBusy;
    const nextInMeeting: boolean = patch.inMeeting !== undefined ? patch.inMeeting : s.inMeeting;
    const nextPipActive: boolean = patch.pipActive !== undefined ? patch.pipActive : s.pipActive;
    const nextMeetingState: MeetingUiState = patch.meetingState !== undefined ? patch.meetingState : s.meetingState;
    const nextShareOptions: ShareProtectionOptions = patch.shareOptions !== undefined ? patch.shareOptions : s.shareOptions;
    const nextLandscapeShareRequested: boolean = patch.landscapeShareRequested !== undefined
      ? patch.landscapeShareRequested
      : s.landscapeShareRequested;
    const nextIncomingBanner: IncomingCallBannerState | null = patch.incomingBanner !== undefined
      ? patch.incomingBanner
      : s.incomingBanner;
    const nextCallSession: CallSession | null = patch.callSession !== undefined ? patch.callSession : s.callSession;
    const nextCallRoomHandle: number = patch.callRoomHandle !== undefined ? patch.callRoomHandle : s.callRoomHandle;
    const nextCallMicOn: boolean = patch.callMicOn !== undefined ? patch.callMicOn : s.callMicOn;
    const nextCallSpeakerOn: boolean = patch.callSpeakerOn !== undefined ? patch.callSpeakerOn : s.callSpeakerOn;
    const nextCallCamOn: boolean = patch.callCamOn !== undefined ? patch.callCamOn : s.callCamOn;
    const nextUpdateState: AppUpdateUiState = patch.updateState !== undefined ? patch.updateState : s.updateState;
    const nextStatusBannerText: string = patch.statusBannerText !== undefined ? patch.statusBannerText : s.statusBannerText;
    const nextStatusBannerNonce: number = patch.statusBannerNonce !== undefined
      ? patch.statusBannerNonce
      : (hasNewBannerText ? s.statusBannerNonce + 1 : s.statusBannerNonce);
    const nextDisconnectNoticeMessage: string = patch.disconnectNoticeMessage !== undefined
      ? patch.disconnectNoticeMessage
      : s.disconnectNoticeMessage;
    const nextAppVersion: string = patch.appVersion !== undefined ? patch.appVersion : s.appVersion;
    const nextCopilotMessages: Array<CopilotMessageUi> = patch.copilotMessages !== undefined
      ? patch.copilotMessages
      : s.copilotMessages;
    const nextCopilotBusy: boolean = patch.copilotBusy !== undefined ? patch.copilotBusy : s.copilotBusy;
    const nextCopilotConversationState: CopilotConversationUiState = patch.copilotConversationState !== undefined
      ? patch.copilotConversationState
      : s.copilotConversationState;
    const nextCopilotEndpointConfigured: boolean = patch.copilotEndpointConfigured !== undefined
      ? patch.copilotEndpointConfigured
      : s.copilotEndpointConfigured;
    const nextCopilotProfileSummary: string = patch.copilotProfileSummary !== undefined
      ? patch.copilotProfileSummary
      : s.copilotProfileSummary;
    const nextCopilotPendingImages: Array<CopilotImageAttachment> = patch.copilotPendingImages !== undefined
      ? patch.copilotPendingImages
      : s.copilotPendingImages;
    const nextVoiceInputState: VoiceInputUiState = patch.voiceInputState !== undefined
      ? patch.voiceInputState
      : s.voiceInputState;
    const nextHasChatSecret: boolean = patch.hasChatSecret !== undefined ? patch.hasChatSecret : s.hasChatSecret;
    const nextHasSpeechSecret: boolean = patch.hasSpeechSecret !== undefined ? patch.hasSpeechSecret : s.hasSpeechSecret;
    const nextSavedChatKeyMismatch: AiKeyEndpointMismatch | null = patch.savedChatKeyMismatch !== undefined
      ? patch.savedChatKeyMismatch
      : s.savedChatKeyMismatch;
    const nextChatProbeResult: CopilotProbeResultUi = patch.chatProbeResult !== undefined
      ? patch.chatProbeResult
      : s.chatProbeResult;
    const nextSpeechProbeResult: CopilotProbeResultUi = patch.speechProbeResult !== undefined
      ? patch.speechProbeResult
      : s.speechProbeResult;
    const nextMinutesGenerating: boolean = patch.minutesGenerating !== undefined ? patch.minutesGenerating : s.minutesGenerating;
    const nextMinutesErrorText: string = patch.minutesErrorText !== undefined ? patch.minutesErrorText : s.minutesErrorText;
    const nextMinutesSourceLabel: string = patch.minutesSourceLabel !== undefined
      ? patch.minutesSourceLabel
      : s.minutesSourceLabel;
    const nextCatalogLoading: boolean = patch.catalogLoading !== undefined ? patch.catalogLoading : s.catalogLoading;
    const nextActionBusy: boolean = patch.actionBusy !== undefined ? patch.actionBusy : s.actionBusy;
    const nextReopenLobbyCopilotNonce: number = patch.reopenLobbyCopilotNonce !== undefined
      ? patch.reopenLobbyCopilotNonce
      : s.reopenLobbyCopilotNonce;
    const nextReopenMeetingCopilotNonce: number = patch.reopenMeetingCopilotNonce !== undefined
      ? patch.reopenMeetingCopilotNonce
      : s.reopenMeetingCopilotNonce;
    const nextShareAutoLaunchNonce: number = patch.shareAutoLaunchNonce !== undefined
      ? patch.shareAutoLaunchNonce
      : s.shareAutoLaunchNonce;
    const nextSavedMinutesList: Array<SavedMeetingMinutesItem> = patch.savedMinutesList !== undefined
      ? patch.savedMinutesList
      : s.savedMinutesList;
    const nextOpenMinutesHistorySignal: number = patch.openMinutesHistorySignal !== undefined
      ? patch.openMinutesHistorySignal
      : s.openMinutesHistorySignal;
    const nextActiveSessions: Array<ActiveSessionInfo> = patch.activeSessions !== undefined
      ? patch.activeSessions
      : s.activeSessions;
    const nextActiveSessionsLoading: boolean = patch.activeSessionsLoading !== undefined
      ? patch.activeSessionsLoading
      : s.activeSessionsLoading;
    const nextRevokingSessionId: string = patch.revokingSessionId !== undefined
      ? patch.revokingSessionId
      : s.revokingSessionId;
    const nextViewportPageSyncPage: number = patch.viewportPageSyncPage !== undefined
      ? patch.viewportPageSyncPage
      : s.viewportPageSyncPage;
    const nextViewportPageSyncPageSize: number = patch.viewportPageSyncPageSize !== undefined
      ? patch.viewportPageSyncPageSize
      : s.viewportPageSyncPageSize;
    const nextViewportPageSyncLayoutMode: string = patch.viewportPageSyncLayoutMode !== undefined
      ? patch.viewportPageSyncLayoutMode
      : s.viewportPageSyncLayoutMode;
    const nextViewportPageSyncNonce: number = patch.viewportPageSyncNonce !== undefined
      ? patch.viewportPageSyncNonce
      : s.viewportPageSyncNonce;
    const nextExternalJoinPrefillCode: string = patch.externalJoinPrefillCode !== undefined
      ? patch.externalJoinPrefillCode
      : s.externalJoinPrefillCode;
    const nextExternalJoinPrefillNonce: number = patch.externalJoinPrefillNonce !== undefined
      ? patch.externalJoinPrefillNonce
      : s.externalJoinPrefillNonce;
    const nextActiveWorkspaceMode: WorkspaceMode = patch.activeWorkspaceMode !== undefined
      ? patch.activeWorkspaceMode
      : s.activeWorkspaceMode;
    const nextWorkspaceModeRestartPending: boolean = patch.workspaceModeRestartPending !== undefined
      ? patch.workspaceModeRestartPending
      : s.workspaceModeRestartPending;
    const nextWorkspaceRestartError: string = patch.workspaceRestartError !== undefined
      ? patch.workspaceRestartError
      : s.workspaceRestartError;
    const nextWorkspaceRestartBusy: boolean = patch.workspaceRestartBusy !== undefined
      ? patch.workspaceRestartBusy
      : s.workspaceRestartBusy;
    const nextChannelSettingsOverlayVisible: boolean = patch.channelSettingsOverlayVisible !== undefined
      ? patch.channelSettingsOverlayVisible
      : s.channelSettingsOverlayVisible;

    if (
      nextInitialized === s.initialized &&
      nextSession === s.session &&
      nextProfile === s.profile &&
      nextSavedAccount === s.savedAccount &&
      nextHasSavedToken === s.hasSavedToken &&
      nextBiometricAvailable === s.biometricAvailable &&
      nextBiometricProtected === s.biometricProtected &&
      nextBiometricLoginMode === s.biometricLoginMode &&
      nextShouldAutoPromptBiometric === s.shouldAutoPromptBiometric &&
      nextShouldHideUnprotectedResume === s.shouldHideUnprotectedResume &&
      nextShowBiometricCardOnly === s.showBiometricCardOnly &&
      nextBiometricEnrollPromptVisible === s.biometricEnrollPromptVisible &&
      nextBiometricToggleBusy === s.biometricToggleBusy &&
      nextRememberAccount === s.rememberAccount &&
      nextAutoLogin === s.autoLogin &&
      nextRegUrl === s.regUrl &&
      nextAuthBusy === s.authBusy &&
      nextAuthError === s.authError &&
      nextAuthInfo === s.authInfo &&
      nextSettings === s.settings &&
      nextActiveTab === s.activeTab &&
      nextActiveRoute === s.activeRoute &&
      nextSettingsInSubPage === s.settingsInSubPage &&
      nextSettingsNavRequest === s.settingsNavRequest &&
      nextSettingsResetToRootNonce === s.settingsResetToRootNonce &&
      nextCatalog === s.catalog &&
      nextDirectory === s.directory &&
      nextPresence === s.presence &&
      nextContactSearchQuery === s.contactSearchQuery &&
      nextContactsBusy === s.contactsBusy &&
      nextInMeeting === s.inMeeting &&
      nextPipActive === s.pipActive &&
      nextMeetingState === s.meetingState &&
      nextShareOptions === s.shareOptions &&
      nextLandscapeShareRequested === s.landscapeShareRequested &&
      nextIncomingBanner === s.incomingBanner &&
      nextCallSession === s.callSession &&
      nextCallRoomHandle === s.callRoomHandle &&
      nextCallMicOn === s.callMicOn &&
      nextCallSpeakerOn === s.callSpeakerOn &&
      nextCallCamOn === s.callCamOn &&
      nextUpdateState === s.updateState &&
      nextStatusBannerText === s.statusBannerText &&
      nextStatusBannerNonce === s.statusBannerNonce &&
      nextDisconnectNoticeMessage === s.disconnectNoticeMessage &&
      nextAppVersion === s.appVersion &&
      nextCopilotMessages === s.copilotMessages &&
      nextCopilotBusy === s.copilotBusy &&
      nextCopilotConversationState === s.copilotConversationState &&
      nextCopilotEndpointConfigured === s.copilotEndpointConfigured &&
      nextCopilotProfileSummary === s.copilotProfileSummary &&
      nextCopilotPendingImages === s.copilotPendingImages &&
      nextVoiceInputState === s.voiceInputState &&
      nextHasChatSecret === s.hasChatSecret &&
      nextHasSpeechSecret === s.hasSpeechSecret &&
      nextSavedChatKeyMismatch === s.savedChatKeyMismatch &&
      nextChatProbeResult === s.chatProbeResult &&
      nextSpeechProbeResult === s.speechProbeResult &&
      nextMinutesGenerating === s.minutesGenerating &&
      nextMinutesErrorText === s.minutesErrorText &&
      nextMinutesSourceLabel === s.minutesSourceLabel &&
      nextCatalogLoading === s.catalogLoading &&
      nextActionBusy === s.actionBusy &&
      nextReopenLobbyCopilotNonce === s.reopenLobbyCopilotNonce &&
      nextReopenMeetingCopilotNonce === s.reopenMeetingCopilotNonce &&
      nextShareAutoLaunchNonce === s.shareAutoLaunchNonce &&
      nextSavedMinutesList === s.savedMinutesList &&
      nextOpenMinutesHistorySignal === s.openMinutesHistorySignal &&
      nextActiveSessions === s.activeSessions &&
      nextActiveSessionsLoading === s.activeSessionsLoading &&
      nextRevokingSessionId === s.revokingSessionId &&
      nextViewportPageSyncPage === s.viewportPageSyncPage &&
      nextViewportPageSyncPageSize === s.viewportPageSyncPageSize &&
      nextViewportPageSyncLayoutMode === s.viewportPageSyncLayoutMode &&
      nextViewportPageSyncNonce === s.viewportPageSyncNonce &&
      nextExternalJoinPrefillCode === s.externalJoinPrefillCode &&
      nextExternalJoinPrefillNonce === s.externalJoinPrefillNonce &&
      nextActiveWorkspaceMode === s.activeWorkspaceMode &&
      nextWorkspaceModeRestartPending === s.workspaceModeRestartPending &&
      nextWorkspaceRestartError === s.workspaceRestartError &&
      nextWorkspaceRestartBusy === s.workspaceRestartBusy &&
      nextChannelSettingsOverlayVisible === s.channelSettingsOverlayVisible
    ) {
      return;
    }

    this.snapshot = {
      initialized: nextInitialized,
      session: nextSession,
      profile: nextProfile,
      savedAccount: nextSavedAccount,
      hasSavedToken: nextHasSavedToken,
      biometricAvailable: nextBiometricAvailable,
      biometricProtected: nextBiometricProtected,
      biometricLoginMode: nextBiometricLoginMode,
      shouldAutoPromptBiometric: nextShouldAutoPromptBiometric,
      shouldHideUnprotectedResume: nextShouldHideUnprotectedResume,
      showBiometricCardOnly: nextShowBiometricCardOnly,
      biometricEnrollPromptVisible: nextBiometricEnrollPromptVisible,
      biometricToggleBusy: nextBiometricToggleBusy,
      rememberAccount: nextRememberAccount,
      autoLogin: nextAutoLogin,
      regUrl: nextRegUrl,
      authBusy: nextAuthBusy,
      authError: nextAuthError,
      authInfo: nextAuthInfo,
      settings: nextSettings,
      activeTab: nextActiveTab,
      activeRoute: nextActiveRoute,
      settingsInSubPage: nextSettingsInSubPage,
      settingsNavRequest: nextSettingsNavRequest,
      settingsResetToRootNonce: nextSettingsResetToRootNonce,
      catalog: nextCatalog,
      directory: nextDirectory,
      presence: nextPresence,
      contactSearchQuery: nextContactSearchQuery,
      contactsBusy: nextContactsBusy,
      inMeeting: nextInMeeting,
      pipActive: nextPipActive,
      meetingState: nextMeetingState,
      shareOptions: nextShareOptions,
      landscapeShareRequested: nextLandscapeShareRequested,
      incomingBanner: nextIncomingBanner,
      callSession: nextCallSession,
      callRoomHandle: nextCallRoomHandle,
      callMicOn: nextCallMicOn,
      callSpeakerOn: nextCallSpeakerOn,
      callCamOn: nextCallCamOn,
      updateState: nextUpdateState,
      statusBannerText: nextStatusBannerText,
      statusBannerNonce: nextStatusBannerNonce,
      disconnectNoticeMessage: nextDisconnectNoticeMessage,
      appVersion: nextAppVersion,
      copilotMessages: nextCopilotMessages,
      copilotBusy: nextCopilotBusy,
      copilotConversationState: nextCopilotConversationState,
      copilotEndpointConfigured: nextCopilotEndpointConfigured,
      copilotProfileSummary: nextCopilotProfileSummary,
      copilotPendingImages: nextCopilotPendingImages,
      voiceInputState: nextVoiceInputState,
      hasChatSecret: nextHasChatSecret,
      hasSpeechSecret: nextHasSpeechSecret,
      savedChatKeyMismatch: nextSavedChatKeyMismatch,
      chatProbeResult: nextChatProbeResult,
      speechProbeResult: nextSpeechProbeResult,
      minutesGenerating: nextMinutesGenerating,
      minutesErrorText: nextMinutesErrorText,
      minutesSourceLabel: nextMinutesSourceLabel,
      catalogLoading: nextCatalogLoading,
      actionBusy: nextActionBusy,
      reopenLobbyCopilotNonce: nextReopenLobbyCopilotNonce,
      reopenMeetingCopilotNonce: nextReopenMeetingCopilotNonce,
      shareAutoLaunchNonce: nextShareAutoLaunchNonce,
      savedMinutesList: nextSavedMinutesList,
      openMinutesHistorySignal: nextOpenMinutesHistorySignal,
      activeSessions: nextActiveSessions,
      activeSessionsLoading: nextActiveSessionsLoading,
      revokingSessionId: nextRevokingSessionId,
      viewportPageSyncPage: nextViewportPageSyncPage,
      viewportPageSyncPageSize: nextViewportPageSyncPageSize,
      viewportPageSyncLayoutMode: nextViewportPageSyncLayoutMode,
      viewportPageSyncNonce: nextViewportPageSyncNonce,
      externalJoinPrefillCode: nextExternalJoinPrefillCode,
      externalJoinPrefillNonce: nextExternalJoinPrefillNonce,
      activeWorkspaceMode: nextActiveWorkspaceMode,
      workspaceModeRestartPending: nextWorkspaceModeRestartPending,
      workspaceRestartError: nextWorkspaceRestartError,
      workspaceRestartBusy: nextWorkspaceRestartBusy,
      channelSettingsOverlayVisible: nextChannelSettingsOverlayVisible
    };

    if (this.snapshotBatchDepth > 0) {
      this.snapshotBatchDirty = true;
    } else {
      this.emitSnapshot();
    }
  }

  private async ensureCustomThemeRestoredAsync(effectMode: string, force: boolean = false): Promise<void> {
    const mySeq: number = this.settingsStore.currentCustomThemeRequestSeq();
    const loaded: boolean = await this.settingsStore.restorePersistedCustomThemeIfNeeded(effectMode, force);
    if (mySeq !== this.settingsStore.currentCustomThemeRequestSeq()) {
      return;
    }
    CohavoraTheme.syncEffectiveAppearanceMode();
    if (effectMode === 'custom' && !loaded && (this.pendingSettings ?? this.snapshot.settings).visualEffectMode === 'custom') {
      const next: UserSettings = copyUserSettings(this.pendingSettings ?? this.snapshot.settings);
      next.visualEffectMode = 'off';
      await this.handleUpdateSettings(next);
      return;
    }
    const palette = CohavoraTheme.currentPalette();
    EntryRuntimeBridge.updateSystemBarAppearance(this.snapshot.inMeeting || palette.isDark);
  }

  private applySettingsSideEffects(next: UserSettings): void {
    CohavoraTheme.setVisualEffectMode(next.visualEffectMode);
    CohavoraTheme.setPanelOpacityDelta(next.panelOpacityDelta);
    try {
      KernelNativeBridge.setVisualEffectIdlePowerSave(next.backgroundIdlePowerSave);
    } catch (fxErr) {
      CohavoraLogger.warn(LOG_TAG, 'setVisualEffectIdlePowerSave', fxErr as Object);
    }
    CohavoraTheme.setAppearanceMode(next.appearanceMode);
    let systemLang: string = '';
    try {
      systemLang = i18n.System.getSystemLanguage();
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'getSystemLanguage', CohavoraLogger.formatSafeError(err as Object));
      systemLang = '';
    }
    AppStrings.setLanguagePreference(next.appLanguage, systemLang);
    AppStorage.setOrCreate(APP_LANGUAGE_STORAGE_KEY, AppStrings.currentLanguageCode());
    try {
      i18n.System.setAppPreferredLanguage(AppLocale.preferredOhosLanguageTag(next.appLanguage));
    } catch (langErr) {
      CohavoraLogger.debug(LOG_TAG, 'setAppPreferredLanguage', CohavoraLogger.formatSafeError(langErr as Object));
    }
    const palette = CohavoraTheme.currentPalette();
    EntryRuntimeBridge.updateSystemBarAppearance(this.snapshot.inMeeting || palette.isDark);
    this.httpClient.setTrustUserCa(next.trustUserCa);
    this.syncWebSocketTlsTrustPolicy(next.trustUserCa);
    try {
      KernelNativeBridge.setTrustUserCa(next.trustUserCa);
    } catch (caErr) {
      CohavoraLogger.warn(LOG_TAG, 'setTrustUserCa', caErr as Object);
    }
    try {
      if (next.videoEncoderMode === VideoEncoderMode.HARDWARE_FIRST) {
        KernelInfoProvider.setVideoEncoderPreference(KernelVideoEncoderPreference.HARDWARE_FIRST);
      } else if (next.videoEncoderMode === VideoEncoderMode.SOFTWARE_ONLY) {
        KernelInfoProvider.setVideoEncoderPreference(KernelVideoEncoderPreference.SOFTWARE_ONLY);
      } else {
        KernelInfoProvider.setVideoEncoderPreference(KernelVideoEncoderPreference.AUTO);
      }
    } catch (encErr) {
      CohavoraLogger.warn(LOG_TAG, 'setVideoEncoderPreference', encErr as Object);
    }
  }

  private syncWebSocketTlsTrustPolicy(trustUserCa: boolean): void {
    this.wsCaBundleGeneration += 1;
    const gen: number = this.wsCaBundleGeneration;
    if (!trustUserCa) {
      this.eventStream.setTrustCaBundlePath('');
      return;
    }
    const caBundlePath: string = `${this.context.cacheDir}/cohavora_ws_ca_bundle.pem`;
    this.httpClient.buildMergedCaPemBundleAsync(caBundlePath).then((writtenPath: string) => {
      if (gen !== this.wsCaBundleGeneration || !this.snapshot.settings.trustUserCa) {
        return;
      }
      this.eventStream.setTrustCaBundlePath(writtenPath);
    }).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'syncWebSocketTlsTrustPolicy', err);
    });
  }

  // --- EntryHostListener ---

  public onForegroundChanged(foreground: boolean): void {
    this.appInForeground = foreground;
    this.meetingEngine.setRemoteControlForeground(foreground);
    const s: SessionUiSnapshot = this.snapshot;
    if (foreground) {
      this.pipAndSubWindow.dismissActivePipForForeground();
      if (s.session === null && s.initialized && this.credentialStore.isBiometricProtected()) {
        const bioReadyNow: boolean = AuthBiometricHelper.isDeviceBiometricReady();
        const fgDecision = BusinessNativeBridge.biometricPolicyEvaluate({
          hasSavedToken: s.hasSavedToken,
          biometricProtected: true,
          deviceBiometricReady: bioReadyNow,
          lockedByUser: this.credentialStore.isLockedByUser(),
          exitedFromError: this.exitedFromError,
          rememberAccount: s.rememberAccount,
          enrollPromptDismissed: false,
          isGuest: false,
          isColdStart: false,
          biometricPromptActive: this.biometricPromptActive
        });
        if (fgDecision.shouldInvalidateBiometricBinding) {
          this.credentialStore.clearActiveSession().then(() => {
            const postClear = BusinessNativeBridge.biometricPolicyEvaluate({
              hasSavedToken: false,
              biometricProtected: false,
              deviceBiometricReady: bioReadyNow,
              lockedByUser: false,
              exitedFromError: this.exitedFromError,
              rememberAccount: s.rememberAccount,
              enrollPromptDismissed: false,
              isGuest: false,
              isColdStart: false,
              biometricPromptActive: false
            });
            this.patchSnapshot({
              hasSavedToken: false,
              biometricAvailable: bioReadyNow,
              biometricProtected: false,
              biometricLoginMode: postClear.loginMode,
              shouldAutoPromptBiometric: postClear.shouldAutoPromptBiometric,
              shouldHideUnprotectedResume: postClear.shouldHideUnprotectedResume,
              showBiometricCardOnly: postClear.showPasswordFormAndBiometricCardOnly,
              authInfo: EntryStrings.biometricInvalidatedBanner()
            });
          }).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'foreground.clearInvalidBio', err);
          });
        } else if (!s.biometricAvailable && bioReadyNow) {
          this.patchSnapshot({ biometricAvailable: true });
        }
      }
      if (s.session !== null && s.session.imToken.length > 0) {
        this.httpClient.evictIdleConnections();
        const isGuest: boolean = isGuestAuthSession(s.session);
        const isLocalOnlyGuest: boolean = isLocalOnlyGuestAuthSession(s.session);
        const refreshDelayMs: number = (
          !isLocalOnlyGuest &&
          (s.session.refreshToken ?? '').length > 0 &&
          (s.session.accessTokenExpiresAtMs ?? 0) > 0
        )
          ? AuthRequestPolicy.nextProactiveRefreshDelayMs(
              Date.now(),
              s.session.serverClockOffsetMs ?? 0,
              s.session.accessIssuedAtMs ?? 0,
              s.session.accessTokenExpiresAtMs ?? 0,
              0
            )
          : -1;
        if (refreshDelayMs >= 0 && refreshDelayMs <= 60000) {
          this.refreshAccessTokenSingleFlight('').then(() => {
            if (!isGuest) {
              this.eventStream.reconnectNow(true);
            }
          }).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'foreground.proactiveRefresh', err);
            if (!isGuest) {
              this.eventStream.reconnectNow(true);
            }
          });
        } else if (!isGuest) {
          this.eventStream.reconnectNow(true);
        }
        if (!isGuest) {
          this.callCoord.checkActiveIncomingCall().catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'foreground.checkActiveCall', err);
          });
          this.pushStore.syncToServer(this.httpClient, s.session.userId, s.session.serverBaseUrl).then((synced: boolean) => {
            if (!synced) {
              return this.pushStore.refreshTokenAndRegister(this.httpClient, s.session!.userId, s.session!.serverBaseUrl);
            }
            return '';
          }).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'foreground.syncPush', err);
          });
        }
      }
    } else {
      this.pipAndSubWindow.notifyHostBackgrounded();
      this.copilotCoord.onAppBackgrounded();
      this.flushPendingSinceSeq().catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'background.flushSinceSeq', err);
      });
    }
    this.syncMeetingAndCallPlatformState();
  }

  public onMainWindowVisible(): void {
    this.pipAndSubWindow.dismissActivePipForForeground();
  }

  public onSystemLanguageChanged(langHint: string): void {
    AppStrings.setLanguagePreference(this.snapshot.settings.appLanguage, langHint);
    AppStorage.setOrCreate(APP_LANGUAGE_STORAGE_KEY, AppStrings.currentLanguageCode());
  }

  public onSystemColorModeChanged(isDark: boolean): void {
    CohavoraTheme.setSystemDarkMode(isDark);
    const palette = CohavoraTheme.currentPalette();
    EntryRuntimeBridge.updateSystemBarAppearance(this.snapshot.inMeeting || palette.isDark);
  }

  public onWindowStageAvailable(_stage: window.WindowStage | null): void {
    this.syncMeetingAndCallPlatformState();
  }

  public onPushTokenUpdated(token: string): void {
    const sess: AuthSession | null = this.snapshot.session;
    const uid: string = sess !== null ? sess.userId : '';
    const baseUrl: string = sess !== null ? sess.serverBaseUrl : '';
    this.pushStore.handleUpdatedToken(token, this.httpClient, uid, baseUrl).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'onPushTokenUpdated', err);
    });
  }

  public onWantCommand(cmd: EntryAbilityWantCommand): void {
    if (cmd.debugPushWakeJson !== undefined && cmd.debugPushWakeJson.length > 0) {
      const dbgSignal: PushWakeSignal | null = PushRegistrationStore.parseWakeSignal(cmd.debugPushWakeJson);
      if (dbgSignal !== null) {
        this.callCoord.handlePushWakeSignal(dbgSignal).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'want.debugPushWake', err);
        });
      }
    }
    if (cmd.voipPushSignalJson !== undefined && cmd.voipPushSignalJson.length > 0) {
      const pushSignal: PushWakeSignal | null = PushRegistrationStore.parseWakeSignal(cmd.voipPushSignalJson);
      if (pushSignal !== null) {
        this.callCoord.handlePushWakeSignal(pushSignal).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'want.voipPushSignal', err);
        });
      }
    }
    if (cmd.voipPushCallId.length > 0) {
      const pushCallType: CallType = parseCallTypeWire(cmd.voipPushCallType);
      if (pushCallType === CallType.UNKNOWN) {
        this.patchSnapshot({ statusBannerText: AppStrings.get('call_unsupported') });
      } else {
        this.callCoord.presentIncomingCallInvite({
          callId: cmd.voipPushCallId,
          roomName: '',
          livekitUrl: '',
          livekitToken: '',
          e2eeRequired: false,
          callerUserId: cmd.voipPushCallerUserId ?? '',
          callerNickname: cmd.voipPushCallerName.length > 0 ? cmd.voipPushCallerName : 'Incoming Call',
          callerFaceUrl: '',
          calleeUserId: this.snapshot.session !== null ? this.snapshot.session.userId : '',
          calleeNickname: '',
          callType: pushCallType,
          createdAtMs: Date.now(),
          timeoutSeconds: 45,
          endReason: ''
        });
        this.httpClient.evictIdleConnections();
        if (this.snapshot.session !== null && this.snapshot.session.imToken.length > 0) {
          this.eventStream.reconnectNow(true);
        }
        this.callCoord.checkActiveIncomingCall().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'want.checkActiveCall', err);
        });
      }
    }
    if (BuildProfile.DEBUG && cmd.automationPort > 0 && cmd.automationSecret.length > 0) {
      this.startAutomationWs(cmd.automationPort, cmd.automationSecret, cmd.automationReadyFile);
    }
    if (cmd.autoLoginAccount.length > 0 && cmd.autoLoginPassword.length > 0 && this.snapshot.session === null) {
      this.login(
        cmd.autoLoginAccount,
        cmd.autoLoginPassword,
        this.snapshot.settings.serverUrl,
        this.snapshot.regUrl,
        this.snapshot.settings.allowHttpCleartext
      ).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'want.autoLogin', err);
      });
    }
    if (cmd.callAction === 'accept' && cmd.callId.length > 0) {
      this.acceptIncomingCall(cmd.callId).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'want.acceptCall', err);
      });
    } else if (cmd.callAction === 'decline' && cmd.callId.length > 0) {
      this.declineIncomingCall(cmd.callId).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'want.declineCall', err);
      });
    } else if (cmd.debugIncomingCallId.length > 0) {
      const dbgCallType: CallType = cmd.debugCallType.length > 0
        ? parseCallTypeWire(cmd.debugCallType)
        : CallType.VIDEO;
      if (dbgCallType === CallType.UNKNOWN) {
        this.patchSnapshot({ statusBannerText: AppStrings.get('call_unsupported') });
      } else {
        this.callCoord.presentIncomingCallInvite({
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
          callType: dbgCallType,
          createdAtMs: Date.now(),
          timeoutSeconds: 45,
          endReason: ''
        });
      }
    } else if (cmd.shareAction === 'stop') {
      this.meetingEngine.stopScreenShare().catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'want.stopShare', err);
      });
    } else if (cmd.shareAction === 'toggle_audio') {
      const nextOpts: ShareProtectionOptions = copyShareProtectionOptions(this.snapshot.shareOptions);
      nextOpts.captureSystemAudio = !nextOpts.captureSystemAudio;
      this.updateShareOptions(nextOpts);
      this.meetingEngine.setShareSystemAudioEnabled(nextOpts.captureSystemAudio);
    } else if (cmd.shareAction === 'return') {
      if (this.snapshot.inMeeting) {
        this.patchSnapshot({ activeTab: 'meeting', activeRoute: AppSecondaryRoute.NONE });
      }
    } else if (cmd.meetingId.length > 0) {
      const targetMeetingId: string = cmd.meetingId.trim();
      if (targetMeetingId.length > 0) {
        if (cmd.isSelfCaller === true) {
          if (this.snapshot.session !== null) {
            this.joinMeeting(
              targetMeetingId,
              '',
              this.snapshot.settings.defaultMicOn,
              this.snapshot.settings.defaultCameraOn,
              this.snapshot.settings.e2eeEnabled,
              ''
            ).catch((err: Object) => {
              CohavoraLogger.warn(LOG_TAG, 'want.joinMeeting', err);
            });
          }
        } else if (this.snapshot.session !== null) {
          this.presentExternalJoinPrefill(targetMeetingId);
        } else {
          this.pendingExternalJoinMeetingId = targetMeetingId;
        }
      }
    }
  }

  private presentExternalJoinPrefill(rawMeetingId: string): void {
    const cleanId: string = rawMeetingId.trim();
    if (cleanId.length === 0) {
      return;
    }
    if (this.snapshot.inMeeting && this.snapshot.meetingState.meetingId === cleanId) {
      this.patchSnapshot({
        activeTab: 'meeting',
        activeRoute: AppSecondaryRoute.NONE
      });
      return;
    }
    this.patchSnapshot({
      activeTab: 'home',
      activeRoute: AppSecondaryRoute.NONE,
      externalJoinPrefillCode: cleanId,
      externalJoinPrefillNonce: this.snapshot.externalJoinPrefillNonce + 1
    });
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
    if (this.snapshot.channelSettingsOverlayVisible) {
      if (this.settingsBackHandler !== null && this.settingsBackHandler()) {
        return true;
      }
      this.closeChannelSettingsOverlay();
      return true;
    }
    if (this.snapshot.activeTab === 'settings' && this.settingsBackHandler !== null) {
      if (this.settingsBackHandler()) {
        return true;
      }
    }
    if (
      this.snapshot.activeTab === 'settings' &&
      this.returnToMeetingFromSettings &&
      this.snapshot.inMeeting
    ) {
      this.returnToMeetingFromSettings = false;
      this.patchSnapshot({
        activeTab: 'meeting',
        activeRoute: AppSecondaryRoute.NONE
      });
      return true;
    }
    if (this.snapshot.inMeeting && this.snapshot.activeTab === 'meeting') {
      this.patchSnapshot({ activeTab: 'home' });
      return true;
    }
    return false;
  }

  // --- Auth & Session ---

  public getLoginCallbacks(): LoginCallbacks {
    if (this.cachedLoginCallbacks !== null) {
      return this.cachedLoginCallbacks;
    }
    this.cachedLoginCallbacks = {
      onLogin: (account: string, password: string, serverUrl: string, regUrl: string, allowHttp: boolean) => {
        this.login(account, password, serverUrl, regUrl, allowHttp).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'loginCb.onLogin', err);
        });
      },
      onRegister: (
        account: string,
        nickname: string,
        password: string,
        serverUrl: string,
        regUrl: string,
        allowHttp: boolean
      ) => {
        this.registerAccount(account, nickname, password, serverUrl, regUrl, allowHttp).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'loginCb.onRegister', err);
        });
      },
      onGuestLogin: (nickname: string, serverUrl: string, allowHttp: boolean) => {
        this.guestLogin(nickname, serverUrl, allowHttp).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'loginCb.onGuestLogin', err);
        });
      },
      onResumeSession: () => {
        if (this.credentialStore.isBiometricProtected()) {
          this.biometricResumeSavedSession().catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'loginCb.biometricResume', err);
          });
        } else {
          this.resumeSavedSession().catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'loginCb.resumeSession', err);
          });
        }
      },
      onBiometricLogin: () => {
        this.biometricResumeSavedSession().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'loginCb.onBiometricLogin', err);
        });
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
        }).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'loginCb.savePrefs', err);
        });
      }
    };
    return this.cachedLoginCallbacks;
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
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'login.persistPrefs', err as Object);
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
    body['deviceID'] = this.credentialStore.getOrCreateDeviceId();
    body['platform'] = 'harmonyos';
    const resolvedDevName: string = (deviceInfo.marketName && deviceInfo.marketName.length > 0)
      ? deviceInfo.marketName
      : ((deviceInfo.productModel && deviceInfo.productModel.length > 0)
          ? deviceInfo.productModel
          : (deviceInfo.brand && deviceInfo.brand.length > 0 ? deviceInfo.brand : 'HarmonyOS'));
    body['deviceName'] = resolvedDevName;
    body['appVersion'] = this.runtimeVersionName;
    const res = await this.httpClient.postJson<AuthSession>(
      OpenMeetingEndpoints.LOGIN,
      body,
      (rec: Record<string, Object>) => OpenMeetingJsonParsers.parseAuthSession(rec, canonicalServer, allowHttp, trimmedAccount),
      canonicalServer
    );
    if (!res.ok || res.data === null) {
      this.patchSnapshot({
        authBusy: false,
        authError: res.errMsg.length > 0 ? res.errMsg : AppStrings.get('error_network_unavailable')
      });
      return false;
    }
    await this.credentialStore.setLockedByUser(false);
    this.exitedFromError = false;
    this.isColdStartLogin = false;
    const prevScope: string = this.credentialStore.getActiveScopeKey();
    const nextScope: string = AccountScope.create(res.data.serverBaseUrl, res.data.userId).scopeKey;
    const keepExistingBio: boolean =
      this.snapshot.rememberAccount &&
      this.credentialStore.isBiometricProtected() &&
      prevScope === nextScope;
    await this.completeAuthenticatedLogin(
      res.data,
      this.snapshot.rememberAccount,
      true,
      keepExistingBio
    );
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

  public async guestLogin(nickname: string, serverUrl: string, allowHttp: boolean): Promise<void> {
    const cleanNick: string = nickname.trim().length > 0
      ? nickname.trim()
      : `${EntryStrings.guestPrefix()}${Math.floor(1000 + (Date.now() % 9000))}`;
    const trimmedServer: string = serverUrl.trim();
    if (trimmedServer.length === 0) {
      const offlineSession: AuthSession = {
        serverBaseUrl: this.snapshot.settings.serverUrl,
        userId: `guest_local_${Math.floor(100000 + (Date.now() % 900000))}`,
        account: '',
        imToken: '',
        chatToken: '',
        nickname: cleanNick,
        faceUrl: '',
        expiresAtMs: 0,
        allowHttpCleartext: allowHttp,
        isGuest: true,
        isLocalOnlyGuest: true
      };
      await this.completeAuthenticatedLogin(offlineSession, false, false, false);
      this.patchSnapshot({ statusBannerText: EntryStrings.guestOfflineDirectModeInfo() });
      return;
    }

    const evalRes: ServiceEndpointEvaluation = ServiceEndpointPolicy.evaluate(trimmedServer, allowHttp);
    if (!evalRes.isRequestAllowed()) {
      this.patchSnapshot({ authBusy: false, authError: evalRes.getReason() });
      return;
    }
    const canonicalServer: string = evalRes.canonicalUrl;
    const updatedSettings: UserSettings = copyUserSettings(this.snapshot.settings);
    updatedSettings.serverUrl = canonicalServer;
    updatedSettings.allowHttpCleartext = allowHttp;
    await this.settingsStore.save(updatedSettings);
    this.httpClient.configureEndpoint(canonicalServer, allowHttp);

    this.patchSnapshot({
      settings: updatedSettings,
      authBusy: true,
      authError: '',
      authInfo: ''
    });

    const body: Record<string, Object> = {};
    body['nickname'] = cleanNick;
    body['deviceID'] = this.credentialStore.getOrCreateDeviceId();
    body['platform'] = 'harmonyos';
    const resolvedDevName: string = (deviceInfo.marketName && deviceInfo.marketName.length > 0)
      ? deviceInfo.marketName
      : ((deviceInfo.productModel && deviceInfo.productModel.length > 0)
          ? deviceInfo.productModel
          : (deviceInfo.brand && deviceInfo.brand.length > 0 ? deviceInfo.brand : 'HarmonyOS'));
    body['deviceName'] = resolvedDevName;
    body['appVersion'] = this.runtimeVersionName;

    const res = await this.httpClient.postJson<AuthSession>(
      OpenMeetingEndpoints.GUEST_LOGIN,
      body,
      (rec: Record<string, Object>) => OpenMeetingJsonParsers.parseAuthSession(rec, canonicalServer, allowHttp, ''),
      canonicalServer
    );
    if (res.ok && res.data !== null) {
      res.data.isGuest = true;
      res.data.isLocalOnlyGuest = false;
      this.exitedFromError = false;
      this.isColdStartLogin = false;
      await this.completeAuthenticatedLogin(res.data, false, false, false);
      return;
    }

    const serverUnreachable: boolean =
      res.httpStatus === 0 || res.httpStatus === 404 || res.httpStatus >= 500 || res.errCode < 0;
    if (serverUnreachable) {
      const fallbackSession: AuthSession = {
        serverBaseUrl: canonicalServer,
        userId: `guest_local_${Math.floor(100000 + (Date.now() % 900000))}`,
        account: '',
        imToken: '',
        chatToken: '',
        nickname: cleanNick,
        faceUrl: '',
        expiresAtMs: 0,
        allowHttpCleartext: allowHttp,
        isGuest: true,
        isLocalOnlyGuest: true
      };
      this.exitedFromError = false;
      this.isColdStartLogin = false;
      await this.completeAuthenticatedLogin(fallbackSession, false, false, false);
      this.patchSnapshot({ statusBannerText: EntryStrings.guestOfflineDirectModeInfo() });
      return;
    }

    this.patchSnapshot({
      authBusy: false,
      authError: res.errMsg.length > 0 ? res.errMsg : AppStrings.get('error_network_unavailable')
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

  public consumeBiometricAutoPrompt(): void {
    this.isColdStartLogin = false;
    if (this.snapshot.shouldAutoPromptBiometric) {
      this.patchSnapshot({ shouldAutoPromptBiometric: false });
    }
  }

  public async clearSavedCredentialsFromLogin(): Promise<void> {
    await this.credentialStore.clearActiveSession();
    this.exitedFromError = false;
    this.isColdStartLogin = false;
    const bioAvailable: boolean = AuthBiometricHelper.isDeviceBiometricReady();
    const decision = BusinessNativeBridge.biometricPolicyEvaluate({
      hasSavedToken: false,
      biometricProtected: false,
      deviceBiometricReady: bioAvailable,
      lockedByUser: false,
      exitedFromError: false,
      rememberAccount: this.snapshot.rememberAccount,
      enrollPromptDismissed: false,
      isGuest: false,
      isColdStart: false,
      biometricPromptActive: false
    });
    this.patchSnapshot({
      hasSavedToken: false,
      biometricAvailable: bioAvailable,
      biometricProtected: false,
      biometricLoginMode: decision.loginMode,
      shouldAutoPromptBiometric: decision.shouldAutoPromptBiometric,
      shouldHideUnprotectedResume: decision.shouldHideUnprotectedResume,
      showBiometricCardOnly: decision.showPasswordFormAndBiometricCardOnly,
      authInfo: '',
      authError: ''
    });
  }

  public async confirmBiometricEnrollment(): Promise<void> {
    this.patchSnapshot({ biometricEnrollPromptVisible: false });
    const sess: AuthSession | null = this.snapshot.session;
    if (sess === null || sess.imToken.length === 0) {
      return;
    }
    if (!AuthBiometricHelper.isDeviceBiometricReady()) {
      this.patchSnapshot({
        biometricAvailable: false,
        statusBannerText: EntryStrings.biometricUnavailableToast()
      });
      return;
    }
    let challenge: Uint8Array;
    try {
      challenge = cryptoFramework.createRandom().generateRandomSync(16).data;
    } catch (rngErr) {
      CohavoraLogger.warn(LOG_TAG, 'biometricEnroll.rng', rngErr as Object);
      this.patchSnapshot({ statusBannerText: EntryStrings.biometricUnavailableToast() });
      return;
    }
    this.biometricPromptActive = true;
    try {
      const authRes: BiometricTokenResult = await AuthBiometricHelper.authenticateWithChallenge(
        challenge,
        EntryStrings.biometricEnableVerifyTitle(),
        AppStrings.currentLanguageCode()
      );
      if (authRes.status === 'success') {
        await this.credentialStore.saveLoginPrefs({
          rememberAccount: true,
          autoLogin: this.snapshot.autoLogin,
          lastAccount: sess.account ?? sess.userId
        });
        await this.credentialStore.saveSession(sess, true);
        await this.credentialStore.setEnrollPromptDismissed(sess.serverBaseUrl, sess.userId, false);
        const nowProtected: boolean = this.credentialStore.isBiometricProtected();
        this.patchSnapshot({
          rememberAccount: true,
          hasSavedToken: true,
          biometricAvailable: true,
          biometricProtected: nowProtected,
          statusBannerText: nowProtected
            ? EntryStrings.biometricEnabledToast()
            : AppStrings.get('storage_credential_save_failed')
        });
      } else {
        await this.credentialStore.setEnrollPromptDismissed(sess.serverBaseUrl, sess.userId, true);
        if (authRes.status === 'error' && authRes.errorMessage.length > 0) {
          this.patchSnapshot({ statusBannerText: authRes.errorMessage });
        }
      }
    } finally {
      this.biometricPromptActive = false;
    }
  }

  public async dismissBiometricEnrollPrompt(): Promise<void> {
    this.patchSnapshot({ biometricEnrollPromptVisible: false });
    const sess: AuthSession | null = this.snapshot.session;
    if (sess !== null && sess.imToken.length > 0) {
      await this.credentialStore.setEnrollPromptDismissed(sess.serverBaseUrl, sess.userId, true);
    }
  }

  public async toggleBiometricProtection(enabled: boolean): Promise<void> {
    if (this.snapshot.biometricToggleBusy) {
      return;
    }
    const sess: AuthSession | null = this.snapshot.session;
    if (sess === null || sess.imToken.length === 0 || isGuestAuthSession(sess)) {
      return;
    }
    if (enabled) {
      if (!AuthBiometricHelper.isDeviceBiometricReady()) {
        this.patchSnapshot({
          biometricAvailable: false,
          statusBannerText: EntryStrings.biometricUnavailableToast()
        });
        return;
      }
      let challenge: Uint8Array;
      try {
        challenge = cryptoFramework.createRandom().generateRandomSync(16).data;
      } catch (rngErr) {
        CohavoraLogger.warn(LOG_TAG, 'biometricToggle.rng', rngErr as Object);
        this.patchSnapshot({ statusBannerText: EntryStrings.biometricUnavailableToast() });
        return;
      }
      this.patchSnapshot({ biometricToggleBusy: true });
      this.biometricPromptActive = true;
      try {
        const authRes: BiometricTokenResult = await AuthBiometricHelper.authenticateWithChallenge(
          challenge,
          EntryStrings.biometricEnableVerifyTitle(),
          AppStrings.currentLanguageCode()
        );
        if (authRes.status === 'success') {
          await this.credentialStore.saveLoginPrefs({
            rememberAccount: true,
            autoLogin: this.snapshot.autoLogin,
            lastAccount: sess.account ?? sess.userId
          });
          await this.credentialStore.saveSession(sess, true);
          await this.credentialStore.setEnrollPromptDismissed(sess.serverBaseUrl, sess.userId, false);
          const nowProtected: boolean = this.credentialStore.isBiometricProtected();
          this.patchSnapshot({
            biometricToggleBusy: false,
            rememberAccount: true,
            hasSavedToken: true,
            biometricAvailable: true,
            biometricProtected: nowProtected,
            statusBannerText: nowProtected
              ? EntryStrings.biometricEnabledToast()
              : AppStrings.get('storage_credential_save_failed')
          });
        } else {
          this.patchSnapshot({
            biometricToggleBusy: false,
            statusBannerText: authRes.status === 'error' ? authRes.errorMessage : ''
          });
        }
      } finally {
        this.biometricPromptActive = false;
      }
      return;
    }

    this.patchSnapshot({ biometricToggleBusy: true });
    try {
      if (this.snapshot.rememberAccount) {
        await this.credentialStore.saveSession(sess, false);
      } else {
        await this.credentialStore.clearSession(sess.serverBaseUrl, sess.userId);
      }
      this.patchSnapshot({
        biometricToggleBusy: false,
        biometricProtected: false,
        hasSavedToken: this.snapshot.rememberAccount,
        statusBannerText: EntryStrings.biometricDisabledToast()
      });
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'toggleBiometricProtection.disable', err as Object);
      this.patchSnapshot({ biometricToggleBusy: false });
    }
  }

  public async biometricResumeSavedSession(): Promise<void> {
    if (this.biometricPromptActive) {
      return;
    }
    const isProtected: boolean = this.credentialStore.isBiometricProtected();
    if (!AuthBiometricHelper.isDeviceBiometricReady()) {
      if (isProtected) {
        await this.credentialStore.clearActiveSession();
        this.isColdStartLogin = false;
        this.patchSnapshot({
          authBusy: false,
          hasSavedToken: false,
          biometricAvailable: false,
          biometricProtected: false,
          biometricLoginMode: 0,
          shouldAutoPromptBiometric: false,
          shouldHideUnprotectedResume: false,
          showBiometricCardOnly: false,
          authInfo: EntryStrings.biometricInvalidatedBanner()
        });
      }
      return;
    }
    this.biometricPromptActive = true;
    this.patchSnapshot({ authBusy: true, authError: '', shouldAutoPromptBiometric: false });
    let lastBioErr: string = '';
    let lastCanceled: boolean = false;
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
          return new Uint8Array([1]);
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
        await this.credentialStore.clearActiveSession();
        this.patchSnapshot({
          authBusy: false,
          hasSavedToken: false,
          biometricProtected: false,
          biometricLoginMode: 0,
          shouldHideUnprotectedResume: false,
          showBiometricCardOnly: false,
          authError: AppStrings.get('auth_token_expired')
        });
        return;
      }
      await this.credentialStore.setLockedByUser(false);
      this.exitedFromError = false;
      this.isColdStartLogin = false;
      await this.completeAuthenticatedLogin(saved, false, false);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'biometricResumeSavedSession', err as Object);
      this.patchSnapshot({
        authBusy: false,
        authError: lastBioErr.length > 0 ? lastBioErr : AppStrings.get('auth_token_expired')
      });
    } finally {
      this.biometricPromptActive = false;
    }
  }

  private async completeAuthenticatedLogin(
    session: AuthSession,
    persistToken: boolean,
    fromPasswordLogin: boolean = false,
    protectWithBiometricOverride?: boolean
  ): Promise<void> {
    this.authRevision += 1;
    const rev: number = this.authRevision;

    this.httpClient.configureEndpoint(session.serverBaseUrl, session.allowHttpCleartext);
    this.httpClient.setTrustUserCa(this.snapshot.settings.trustUserCa);
    this.httpClient.setSession(session);
    const isGuest: boolean = isGuestAuthSession(session);
    const isLocalGuest: boolean = isLocalOnlyGuestAuthSession(session);
    if (persistToken && !isGuest && session.imToken.length > 0) {
      await this.credentialStore.saveSession(
        session,
        protectWithBiometricOverride !== undefined
          ? protectWithBiometricOverride
          : this.credentialStore.isBiometricProtected()
      );
    } else if (fromPasswordLogin && !this.snapshot.rememberAccount) {
      await this.credentialStore.clearActiveSession();
    }

    if (rev !== this.authRevision) return;
    this.callCoord.initForSession(session.userId);
    this.catalogCoordinator?.close();
    this.catalogCoordinator = new MeetingCatalogCoordinatorBridge(rev);

    const cachedEntry: ScopedContactsCacheEntry | null = await this.contactsCoord.loadCachedContacts(
      session.serverBaseUrl,
      session.userId
    );
    if (cachedEntry !== null) {
      this.contactsCoord.applyContactsAndTree(cachedEntry.directory, cachedEntry.orgTree);
    }

    const scope: AccountScope = AccountScope.create(session.serverBaseUrl, session.userId);
    this.cachedAccountScope = scope;
    const sinceSeq: number = await this.contactsCache.loadSinceSeq(scope);
    this.pendingSinceSeq = sinceSeq;
    this.lastFlushedSinceSeq = sinceSeq;

    const bioAvailable: boolean = AuthBiometricHelper.isDeviceBiometricReady();
    const bioProtected: boolean = this.credentialStore.isBiometricProtected();
    const enrollDismissed: boolean = (!isGuest && session.imToken.length > 0)
      ? this.credentialStore.isEnrollPromptDismissed(session.serverBaseUrl, session.userId)
      : true;
    const policyDecision = BusinessNativeBridge.biometricPolicyEvaluate({
      hasSavedToken: !isGuest && persistToken ? session.imToken.length > 0 : this.snapshot.hasSavedToken,
      biometricProtected: bioProtected,
      deviceBiometricReady: bioAvailable,
      lockedByUser: false,
      exitedFromError: false,
      rememberAccount: this.snapshot.rememberAccount,
      enrollPromptDismissed: enrollDismissed,
      isGuest: isGuest,
      isColdStart: false,
      biometricPromptActive: this.biometricPromptActive
    });

    this.runSnapshotBatch(() => {
      this.patchSnapshot({
        session: session,
        hasSavedToken: (!isGuest && session.imToken.length > 0 && persistToken) || this.snapshot.hasSavedToken,
        biometricAvailable: bioAvailable,
        biometricProtected: bioProtected,
        biometricLoginMode: policyDecision.loginMode,
        shouldAutoPromptBiometric: false,
        shouldHideUnprotectedResume: policyDecision.shouldHideUnprotectedResume,
        showBiometricCardOnly: policyDecision.showPasswordFormAndBiometricCardOnly,
        biometricEnrollPromptVisible: fromPasswordLogin && policyDecision.shouldShowEnrollPrompt,
        authBusy: false,
        authError: '',
        authInfo: '',
        activeTab: 'home',
        activeSessions: this.normalizeActiveSessions(session.initialActiveSessions ?? [], session.sessionId ?? ''),
        activeSessionsLoading: false,
        revokingSessionId: '',
        copilotPendingImages: [],
        minutesErrorText: ''
      });
      this.scheduleProactiveRefresh(session);
      this.callCoord.bindCallDeclineReceiver();
      this.copilotCoord.cancelVoiceInputQuietly();
      if (this.pendingExternalJoinMeetingId.length > 0) {
        const pendingMeetingId: string = this.pendingExternalJoinMeetingId;
        this.pendingExternalJoinMeetingId = '';
        this.presentExternalJoinPrefill(pendingMeetingId);
      }
      this.copilotCoord.setE2eeAuthorized(false);
      this.aiSecretStore.clearAllMemoryCache();
    });
    await this.copilotCoord.preloadProfileSecrets(this.snapshot.settings);
    this.runSnapshotBatch(() => {
      this.copilotCoord.loadAiHistoryForCurrentAccount();
      this.copilotCoord.syncSecretAndEngineSettings(this.snapshot.settings);
    });

    if (this.appInForeground && !this.notificationPromptAttempted) {
      this.notificationPromptAttempted = true;
      try {
        notificationManager.requestEnableNotification(this.context).catch((err: Object) => {
          CohavoraLogger.debug(LOG_TAG, 'requestNotification', CohavoraLogger.formatSafeError(err));
        });
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'requestNotificationSync', CohavoraLogger.formatSafeError(err));
      }
    }

    const authEvt: Record<string, Object> = {};
    authEvt['loggedIn'] = true;
    authEvt['userId'] = session.userId;
    this.automationHost.publishEvent(AUTOMATION_SUB_AUTH, 'AuthStateChanged', JSON.stringify(authEvt));

    if (!isGuest && !isLocalGuest && session.imToken.length > 0) {
      this.eventStream.start(
        session.serverBaseUrl,
        session.imToken,
        sinceSeq,
        this.httpClient.currentAuthRevision()
      );
      await this.refreshProfileAndCatalog(rev);
      await this.contactsCoord.refreshContactsAndOrg(rev);
      await this.callCoord.checkActiveIncomingCall();
      this.pushStore.syncToServer(this.httpClient, session.userId, session.serverBaseUrl).then((synced: boolean) => {
        if (!synced) {
          return this.pushStore.refreshTokenAndRegister(this.httpClient, session.userId, session.serverBaseUrl);
        }
        return '';
      }).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'login.syncPush', err);
      });
    }
  }

  private async handleSessionRevoked(reason: string): Promise<void> {
    this.exitedFromError = true;
    this.isColdStartLogin = false;
    await this.performLogout(reason.length > 0 ? reason : AppStrings.get('auth_token_expired'), false);
  }

  private resolveRejectionMessage(rejectionV2: CredentialRejectionV2, rawReason: string = ''): string {
    if (rejectionV2 === CredentialRejectionV2.TERMINAL_DUPLICATED_LOGIN) {
      return AppStrings.format('session_kicked_duplicated', rawReason.length > 0 ? rawReason : 'duplicated_login');
    }
    if (rejectionV2 === CredentialRejectionV2.TERMINAL_PASSWORD_CHANGED) {
      return AppStrings.get('session_kicked_password_changed');
    }
    if (rejectionV2 === CredentialRejectionV2.TERMINAL_ACCOUNT_DISABLED) {
      return AppStrings.get('session_kicked_account_disabled');
    }
    if (rejectionV2 === CredentialRejectionV2.TERMINAL_SESSION_REVOKED) {
      return AppStrings.get('session_kicked_revoked');
    }
    if (rejectionV2 === CredentialRejectionV2.TERMINAL_REFRESH_EXPIRED) {
      return AppStrings.get('session_refresh_expired');
    }
    if (rawReason.length > 0) {
      return rawReason;
    }
    return AppStrings.get('auth_token_expired');
  }

  private handleCredentialRejectedV2(authRev: number, rejectionV2: CredentialRejectionV2): void {
    if (
      authRev !== this.httpClient.currentAuthRevision() ||
      isLocalOnlyGuestAuthSession(this.snapshot.session)
    ) {
      return;
    }
    const effect = BusinessNativeBridge.biometricPolicyOnServerRejection(rejectionV2);
    if (!effect.shouldClearSavedCredentials && !effect.shouldStopEventStream) {
      return;
    }
    this.exitedFromError = true;
    this.isColdStartLogin = false;
    this.executeLogoutFlow(
      this.resolveRejectionMessage(rejectionV2),
      effect.shouldRevokeServerToken,
      effect.shouldClearSavedCredentials,
      effect.shouldClearBiometricBinding,
      effect.shouldSetLockedByUser,
      effect.shouldUnbindPushToken
    ).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'handleCredentialRejectedV2.logout', err);
    });
  }

  private scheduleProactiveRefresh(session: AuthSession): void {
    if (this.proactiveRefreshTimerId >= 0) {
      clearTimeout(this.proactiveRefreshTimerId);
      this.proactiveRefreshTimerId = -1;
    }
    if ((session.refreshToken ?? '').length === 0 || (session.accessTokenExpiresAtMs ?? 0) <= 0) {
      return;
    }
    const jitter: number = Date.now() % 1000;
    const delayMs: number = AuthRequestPolicy.nextProactiveRefreshDelayMs(
      Date.now(),
      session.serverClockOffsetMs ?? 0,
      session.accessIssuedAtMs ?? 0,
      session.accessTokenExpiresAtMs ?? 0,
      jitter
    );
    if (delayMs < 0) {
      return;
    }
    const authRev: number = this.authRevision;
    this.proactiveRefreshTimerId = setTimeout(() => {
      this.proactiveRefreshTimerId = -1;
      if (authRev !== this.authRevision || this.snapshot.session === null) {
        return;
      }
      this.refreshAccessTokenSingleFlight('').catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'proactiveRefresh', err);
      });
    }, delayMs);
  }

  private async refreshAccessTokenSingleFlight(failedToken: string): Promise<TokenRefreshOutcome> {
    const current: AuthSession | null = this.httpClient.currentSession();
    if (current === null) {
      return { status: TokenRefreshStatus.TERMINAL_FAILURE, newToken: '' };
    }
    if (failedToken.length > 0 && current.imToken !== failedToken && current.imToken.length > 0) {
      return { status: TokenRefreshStatus.REFRESHED, newToken: current.imToken };
    }
    if (this.inFlightRefreshPromise !== null) {
      return this.inFlightRefreshPromise;
    }
    const rt: string = current.refreshToken ?? '';
    if (rt.length === 0) {
      return { status: TokenRefreshStatus.TERMINAL_FAILURE, newToken: '' };
    }
    const capturedAuthRev: number = this.authRevision;
    const capturedHttpRev: number = this.httpClient.currentAuthRevision();
    const deviceId: string = this.credentialStore.getOrCreateDeviceId();

    let settled: boolean = false;
    let task: Promise<TokenRefreshOutcome> | null = null;
    task = (async (): Promise<TokenRefreshOutcome> => {
      try {
        const res = await this.httpClient.refreshToken(rt, deviceId, 'harmonyos');
        const latest: AuthSession | null = this.httpClient.currentSession();
        if (
          this.authRevision !== capturedAuthRev ||
          this.httpClient.currentAuthRevision() !== capturedHttpRev ||
          latest === null
        ) {
          return { status: TokenRefreshStatus.TERMINAL_FAILURE, newToken: '' };
        }
        if (res.ok && res.data !== null) {
          const d: RefreshTokenResult = res.data;
          if (d.tokenVersion > 0 && (latest.tokenVersion ?? 0) > 0 && d.tokenVersion < (latest.tokenVersion ?? 0)) {
            return { status: TokenRefreshStatus.REFRESHED, newToken: latest.imToken };
          }
          const nowMs: number = Date.now();
          const nextClockOffset: number = d.serverTimeMs > 0
            ? d.serverTimeMs - nowMs
            : (latest.serverClockOffsetMs ?? 0);
          const nextAccessExp: number = d.accessTokenExpiresAtMs > 0
            ? d.accessTokenExpiresAtMs
            : (latest.accessTokenExpiresAtMs ?? latest.expiresAtMs);
          const nextRefreshExp: number = d.refreshTokenExpiresAtMs > 0
            ? d.refreshTokenExpiresAtMs
            : (latest.refreshTokenExpiresAtMs ?? 0);
          const nextVer: number = Math.max(d.tokenVersion, latest.tokenVersion ?? 0);
          const updated: AuthSession = {
            serverBaseUrl: latest.serverBaseUrl,
            userId: latest.userId,
            account: latest.account,
            imToken: d.accessToken,
            chatToken: d.accessToken,
            nickname: latest.nickname,
            faceUrl: latest.faceUrl,
            expiresAtMs: nextAccessExp,
            allowHttpCleartext: latest.allowHttpCleartext,
            refreshToken: d.refreshToken.length > 0 ? d.refreshToken : (latest.refreshToken ?? ''),
            sessionId: d.sessionId.length > 0 ? d.sessionId : (latest.sessionId ?? ''),
            tokenVersion: nextVer,
            accessIssuedAtMs: nowMs,
            accessTokenExpiresAtMs: nextAccessExp,
            refreshTokenExpiresAtMs: nextRefreshExp,
            serverClockOffsetMs: nextClockOffset,
            initialActiveSessions: latest.initialActiveSessions,
            isGuest: latest.isGuest,
            isLocalOnlyGuest: latest.isLocalOnlyGuest
          };
          this.httpClient.updateRefreshedSession(updated);
          if (!isGuestAuthSession(updated)) {
            this.eventStream.updateToken(updated.imToken);
          }
          if (this.snapshot.rememberAccount && !isGuestAuthSession(updated)) {
            try {
              await this.credentialStore.saveSession(updated);
            } catch (saveErr) {
              CohavoraLogger.warn(LOG_TAG, 'refreshToken.saveSession', saveErr as Object);
            }
          }
          this.patchSnapshot({ session: updated });
          this.scheduleProactiveRefresh(updated);
          return { status: TokenRefreshStatus.REFRESHED, newToken: updated.imToken };
        }

        const rejV2: CredentialRejectionV2 = AuthRequestPolicy.classifyRejectionV2(
          res.httpStatus,
          res.errCode,
          res.errMsg
        );
        const transportFailed: boolean =
          res.httpStatus === 0 ||
          res.httpStatus === 429 ||
          res.httpStatus === 502 ||
          res.httpStatus === 503 ||
          res.httpStatus === 504 ||
          res.errCode < 0;
        const action: SessionRecoveryAction = AuthRequestPolicy.decideRecoveryAction(
          rejV2,
          transportFailed,
          false
        );
        if (action === SessionRecoveryAction.FORCE_LOGOUT) {
          this.handleCredentialRejectedV2(capturedHttpRev, rejV2);
          return { status: TokenRefreshStatus.TERMINAL_FAILURE, newToken: '' };
        }
        return { status: TokenRefreshStatus.TRANSIENT_FAILURE, newToken: '' };
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'refreshTokenSingleFlight', err as Object);
        return { status: TokenRefreshStatus.TRANSIENT_FAILURE, newToken: '' };
      } finally {
        settled = true;
        if (task !== null && this.inFlightRefreshPromise === task) {
          this.inFlightRefreshPromise = null;
        }
      }
    })();

    if (!settled) {
      this.inFlightRefreshPromise = task;
    }
    return task;
  }

  public async logoutWithChoice(choice: number): Promise<void> {
    const bioProtected: boolean = this.credentialStore.isBiometricProtected();
    const effect = BusinessNativeBridge.biometricPolicyOnLogoutChoice(bioProtected, choice);
    this.exitedFromError = false;
    this.isColdStartLogin = false;
    const banner: string = (choice === 0 && effect.shouldSetLockedByUser)
      ? EntryStrings.biometricLockedKeepInfo()
      : '';
    await this.executeLogoutFlow(
      banner,
      effect.shouldRevokeServerToken,
      effect.shouldClearSavedCredentials,
      effect.shouldClearBiometricBinding,
      effect.shouldSetLockedByUser,
      effect.shouldUnbindPushToken
    );
  }

  public async performLogout(infoBanner: string = '', notifyServer: boolean = true): Promise<void> {
    await this.executeLogoutFlow(infoBanner, notifyServer, true, true, false, true);
  }

  private async executeLogoutFlow(
    infoBanner: string,
    notifyServer: boolean,
    clearSavedCredentials: boolean,
    clearBiometricBinding: boolean,
    setLockedByUser: boolean,
    unbindPush: boolean
  ): Promise<void> {
    this.authRevision += 1;
    this.meetingJoinOpGen += 1;
    this.inFlightRefreshPromise = null;
    this.copilotCoord.flushAiHistoryNow();
    this.clearSessionTimers();
    this.pendingSinceSeq = 0;
    this.lastFlushedSinceSeq = 0;
    this.cachedAccountScope = null;
    this.pendingWirelessShareNonce = 0;
    this.lastShareElapsedMs = 0;
    this.viewportPageIndex = 0;
    this.copilotCoord.clearCallerBeforeAiSettings();
    this.callCoord.unregisterDeclineReceiver();
    const oldSession: AuthSession | null = this.snapshot.session;
    const wasGuest: boolean = isGuestAuthSession(oldSession);
    const effectiveClearSaved: boolean = !wasGuest && clearSavedCredentials;
    const effectiveClearBio: boolean = !wasGuest && clearBiometricBinding;
    const effectiveLockedByUser: boolean = !wasGuest && setLockedByUser;
    const effectiveUnbindPush: boolean = !wasGuest && unbindPush;
    const effectiveNotifyServer: boolean = notifyServer && !isLocalOnlyGuestAuthSession(oldSession);
    this.activeMeetingIsDirectLiveKit = false;
    await this.channelWorkspaceController.leaveActiveVoice(false, 600);
    this.channelWorkspaceController.resetForLogout();
    this.meetingEngine.clearParticipantLocalAudioGains();
    this.networkBoost.deactivate();
    this.eventStream.stop();
    await this.meetingEngine.leaveMeeting('logout');
    await this.hangupCall();
    await this.continuousTask.stop();
    ++this.annotationRequestRevision;
    await this.pipAndSubWindow.cleanupAll();
    await this.shareFloatingController.hide();

    if (oldSession !== null && effectiveUnbindPush) {
      this.pushStore.unregisterDetached(
        this.httpClient,
        oldSession.serverBaseUrl,
        oldSession.imToken,
        oldSession.userId
      );
    }

    if (oldSession !== null && oldSession.imToken.length > 0) {
      if (effectiveNotifyServer) {
        const body: Record<string, Object> = {};
        body['userID'] = oldSession.userId;
        this.httpClient.postJson<boolean>(
          OpenMeetingEndpoints.LOGOUT,
          body,
          (_r: Record<string, Object>) => true,
          oldSession.serverBaseUrl
        ).catch((err: Object) => {
          CohavoraLogger.debug(LOG_TAG, 'logout.notifyServer', CohavoraLogger.formatSafeError(err));
        });
      }
      if (effectiveClearSaved || effectiveClearBio) {
        await this.credentialStore.clearSession(oldSession.serverBaseUrl, oldSession.userId);
        try {
          await this.contactsCache.clearScope(AccountScope.create(oldSession.serverBaseUrl, oldSession.userId));
        } catch (clearErr) {
          CohavoraLogger.warn(LOG_TAG, 'logout.clearContactsScope', clearErr as Object);
        }
      }
    } else if (effectiveClearSaved || effectiveClearBio) {
      await this.credentialStore.clearActiveSession();
      const savedAcct: string = this.snapshot.savedAccount.trim();
      const serverBase: string = this.snapshot.settings.serverUrl.trim();
      if (savedAcct.length > 0 && serverBase.length > 0) {
        try {
          await this.contactsCache.clearScope(AccountScope.create(serverBase, savedAcct));
        } catch (clearErr) {
          CohavoraLogger.warn(LOG_TAG, 'logout.clearSavedContactsScope', clearErr as Object);
        }
      }
    }
    if (!wasGuest) {
      await this.credentialStore.setLockedByUser(effectiveLockedByUser);
    }
    const evaluatedLockedByUser: boolean = wasGuest
      ? this.credentialStore.isLockedByUser()
      : effectiveLockedByUser;
    this.httpClient.setSession(null);

    this.callCoord.closeForLogout();
    if (this.catalogCoordinator !== null) {
      this.catalogCoordinator.close();
      this.catalogCoordinator = null;
    }

    this.scheduleDataSource.updateItems([], (s: ScheduledMeetingItem) => s.meetingId, (a, b) => a.meetingId === b.meetingId);
    this.historyDataSource.updateItems([], (h: MeetingRecordItem) => h.recordId, (a, b) => a.recordId === b.recordId);
    const logoutEvt: Record<string, Object> = {};
    logoutEvt['loggedIn'] = false;
    logoutEvt['userId'] = '';
    logoutEvt['reason'] = infoBanner;
    this.automationHost.publishEvent(AUTOMATION_SUB_AUTH, 'AuthStateChanged', JSON.stringify(logoutEvt));

    this.contactsCoord.resetForLogout();
    this.copilotCoord.cancelVoiceInputQuietly();
    this.copilotCoord.cancelAiMeetingMinutes();
    this.copilotCoord.clearSavedMinutesMemory();
    this.copilotCoord.clearMemoryOnlyProfileSecrets();
    this.aiSecretStore.clearAllMemoryCache();
    this.copilotCoord.setE2eeAuthorized(false);

    const bioAvailable: boolean = AuthBiometricHelper.isDeviceBiometricReady();
    const bioProtected: boolean = !effectiveClearBio && this.credentialStore.isBiometricProtected();
    const hasSaved: boolean = !effectiveClearSaved && await this.credentialStore.hasSavedSessionAvailable();
    const decision = BusinessNativeBridge.biometricPolicyEvaluate({
      hasSavedToken: hasSaved,
      biometricProtected: bioProtected,
      deviceBiometricReady: bioAvailable,
      lockedByUser: evaluatedLockedByUser,
      exitedFromError: this.exitedFromError,
      rememberAccount: this.snapshot.rememberAccount,
      enrollPromptDismissed: false,
      isGuest: false,
      isColdStart: false,
      biometricPromptActive: false
    });

    this.runSnapshotBatch(() => {
      this.patchSnapshot({
        session: null,
        profile: null,
        hasSavedToken: hasSaved,
        biometricAvailable: bioAvailable,
        biometricProtected: bioProtected && hasSaved,
        biometricLoginMode: decision.loginMode,
        shouldAutoPromptBiometric: decision.shouldAutoPromptBiometric,
        shouldHideUnprotectedResume: decision.shouldHideUnprotectedResume,
        showBiometricCardOnly: decision.showPasswordFormAndBiometricCardOnly,
        biometricEnrollPromptVisible: false,
        biometricToggleBusy: false,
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
        savedMinutesList: [],
        chatProbeResult: createIdleCopilotProbeResult(),
        speechProbeResult: createIdleCopilotProbeResult(),
        activeRoute: AppSecondaryRoute.NONE,
        activeTab: 'home',
        settingsNavRequest: null,
        settingsInSubPage: false,
        channelSettingsOverlayVisible: false,
        activeSessions: [],
        activeSessionsLoading: false,
        revokingSessionId: '',
        viewportPageSyncPage: 0,
        viewportPageSyncPageSize: 0,
        viewportPageSyncLayoutMode: '',
        viewportPageSyncNonce: 0
      });
      this.copilotCoord.loadAiHistoryForCurrentAccount();
      this.copilotCoord.syncSecretAndEngineSettings(this.snapshot.settings);
    });
    this.syncMeetingAndCallPlatformState();
  }

  // --- Home / Meetings ---

  public getHomeCallbacks(): HomeCallbacks {
    if (this.cachedHomeCallbacks !== null) {
      return this.cachedHomeCallbacks;
    }
    this.cachedHomeCallbacks = {
      onQuickMeeting: () => {
        this.createImmediateMeeting().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'homeCb.quickMeeting', err);
        });
      },
      onJoinMeeting: (
        code: string,
        password: string,
        micOn: boolean,
        camOn: boolean,
        e2eeEnabled: boolean,
        e2eeKey: string
      ) => {
        this.joinMeeting(code, password, micOn, camOn, e2eeEnabled, e2eeKey).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'homeCb.joinMeeting', err);
        });
      },
      onJoinDirectLiveKit: (
        livekitUrl: string,
        livekitToken: string,
        roomLabel: string,
        micOn: boolean,
        camOn: boolean,
        e2eeEnabled: boolean,
        e2eeKey: string
      ) => {
        this.joinDirectLiveKit(livekitUrl, livekitToken, roomLabel, micOn, camOn, e2eeEnabled, e2eeKey)
          .catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'homeCb.joinDirectLiveKit', err);
          });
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
        ).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'homeCb.scheduleMeeting', err);
        });
      },
      onUpdateScheduledMeeting: (meetingId: string, changes: ScheduledMeetingChanges) => {
        this.updateScheduledMeeting(meetingId, changes).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'homeCb.updateScheduled', err);
        });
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
        this.cancelScheduledMeeting(meetingId).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'homeCb.cancelMeeting', err);
        });
      },
      onEnterScheduledMeeting: (item: ScheduledMeetingItem, password?: string) => {
        const joinWithE2ee: boolean = isScheduledMeetingE2eeEnabled(item);
        this.joinMeeting(
          item.meetingNumber.length > 0 ? item.meetingNumber : item.meetingId,
          password !== undefined ? password : '',
          this.snapshot.settings.defaultMicOn,
          this.snapshot.settings.defaultCameraOn,
          joinWithE2ee,
          ''
        ).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'homeCb.enterScheduled', err);
        });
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
        this.refreshProfileAndCatalog(this.authRevision).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'homeCb.refreshCatalog', err);
        });
      },
      onOpenWirelessShare: () => {
        this.startWirelessShareQuickMeeting(this.snapshot.settings.defaultMicOn, false);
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
      },
      onRefreshActiveSessions: () => {
        this.refreshActiveSessions().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'homeCb.refreshSessions', err);
        });
      },
      onRevokeRemoteSession: (sessionId: string) => {
        this.revokeRemoteSession(sessionId).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'homeCb.revokeSession', err);
        });
      }
    };
    return this.cachedHomeCallbacks;
  }

  private normalizeActiveSessions(
    items: Array<ActiveSessionInfo>,
    currentSessionId: string
  ): Array<ActiveSessionInfo> {
    const cleanSid: string = currentSessionId.trim();
    const out: Array<ActiveSessionInfo> = [];
    for (let i: number = 0; i < items.length; i++) {
      const item: ActiveSessionInfo = items[i];
      const isCur: boolean = cleanSid.length > 0
        ? item.sessionId === cleanSid
        : item.isCurrent;
      out.push({
        sessionId: item.sessionId,
        deviceId: item.deviceId,
        deviceName: item.deviceName,
        appVersion: item.appVersion,
        platform: item.platform,
        platformGroup: item.platformGroup,
        createdAtMs: item.createdAtMs,
        lastActiveAtMs: item.lastActiveAtMs,
        isCurrent: isCur,
        online: isCur ? true : item.online
      });
    }
    out.sort((a: ActiveSessionInfo, b: ActiveSessionInfo) => {
      if (a.isCurrent !== b.isCurrent) {
        return a.isCurrent ? -1 : 1;
      }
      if (a.online !== b.online) {
        return a.online ? -1 : 1;
      }
      return b.lastActiveAtMs - a.lastActiveAtMs;
    });
    return out;
  }

  public async refreshActiveSessions(): Promise<void> {
    const s: AuthSession | null = this.snapshot.session;
    if (s === null || s.imToken.length === 0) {
      return;
    }
    this.patchSnapshot({ activeSessionsLoading: true });
    try {
      const res = await this.httpClient.listUserSessions();
      if (res.ok && res.data !== null) {
        this.patchSnapshot({
          activeSessions: this.normalizeActiveSessions(res.data, s.sessionId ?? ''),
          activeSessionsLoading: false
        });
      } else {
        this.patchSnapshot({ activeSessionsLoading: false });
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'refreshActiveSessions', err as Object);
      this.patchSnapshot({ activeSessionsLoading: false });
    }
  }

  public async revokeRemoteSession(sessionId: string): Promise<void> {
    const cleanId: string = sessionId.trim();
    if (cleanId.length === 0 || this.snapshot.session === null) {
      return;
    }
    this.patchSnapshot({ revokingSessionId: cleanId });
    try {
      const res = await this.httpClient.revokeSession(cleanId);
      if (res.ok) {
        const filtered: Array<ActiveSessionInfo> = [];
        for (let i: number = 0; i < this.snapshot.activeSessions.length; i++) {
          const item: ActiveSessionInfo = this.snapshot.activeSessions[i];
          if (item.sessionId !== cleanId) {
            filtered.push(item);
          }
        }
        this.patchSnapshot({
          activeSessions: filtered,
          revokingSessionId: ''
        });
        await this.refreshActiveSessions();
      } else {
        this.patchSnapshot({ revokingSessionId: '' });
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'revokeRemoteSession', err as Object);
      this.patchSnapshot({ revokingSessionId: '' });
    }
  }

  private async refreshProfileAndCatalog(rev: number): Promise<void> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null || session.imToken.length === 0 || isGuestAuthSession(session)) {
      return;
    }
    const bridge = this.catalogCoordinator;
    if (bridge === null || rev !== this.authRevision) return;
    const ticket = bridge.beginRefresh();
    if (!ticket.accepted) return;
    this.catalogGeneration = ticket.generation;
    let catalog: MeetingScheduleCatalog | null = null;
    this.patchSnapshot({ catalogLoading: true });
    try {
      const profBody: Record<string, Object> = {};
      profBody['targetUserID'] = session.userId;
      const profRes = await this.httpClient.postJson<UserProfile>(
        OpenMeetingEndpoints.USER_GET_PROFILE,
        profBody,
        OpenMeetingJsonParsers.parseUserProfile
      );
      if (rev !== this.authRevision || bridge !== this.catalogCoordinator ||
          this.catalogGeneration !== ticket.generation) {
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
      if (catRes.ok) catalog = catRes.data;
    } finally {
      if (rev === this.authRevision && bridge === this.catalogCoordinator) {
        const result = bridge.completeRefresh(ticket.generation, catalog !== null);
        if (result.accepted && this.catalogGeneration === ticket.generation) {
          if (result.commitSnapshot && catalog !== null) {
            this.scheduleDataSource.updateItems(catalog.upcomingMeetings, scheduleItemKey, scheduleItemSameContent);
            this.historyDataSource.updateItems(catalog.meetingRecords, historyRecordKey, historyRecordSameContent);
            this.patchSnapshot({ catalog: catalog, catalogLoading: false });
          } else {
            this.patchSnapshot({ catalogLoading: false });
          }
        }
      }
    }
  }

  private async writeSchedule(path: string, body: Record<string, Object>, e2ee?: boolean): Promise<Record<string, Object> | null> {
    const bridge = this.catalogCoordinator;
    if (bridge === null) return null;
    const rev: number = this.authRevision;
    const ticket = bridge.beginWrite();
    if (!ticket.accepted) return null;
    let ok: boolean = false;
    let result: Record<string, Object> | null = null;
    try {
      const response = await this.httpClient.postJson<Record<string, Object>>(
        path, body, (rec: Record<string, Object>) => rec, '', e2ee
      );
      ok = response.ok;
      result = response.data;
      if (ok && path === OpenMeetingEndpoints.BOOK_MEETING) {
        const detail: Record<string, Object> | null = result === null ? null : JsonFieldReader.obj(result, 'detail');
        ok = detail !== null && OpenMeetingJsonParsers.parseScheduledMeeting(detail).meetingId.length > 0;
      }
    } finally {
      if (rev === this.authRevision && bridge === this.catalogCoordinator) {
        const done = bridge.completeWrite(ticket.writeId, ok);
        // Reconcile even an unsuccessful request: a timeout can follow a server commit.
        if (done.accepted && (done.shouldRefreshUpcoming || !ok)) await this.refreshProfileAndCatalog(rev);
      }
    }
    return ok && rev === this.authRevision && bridge === this.catalogCoordinator ? result : null;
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
        activeTab: 'meeting',
        activeRoute: AppSecondaryRoute.NONE,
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

  private isMeetingLoginCurrent(session: AuthSession | null, revision: number): boolean {
    // A proactive token refresh replaces AuthSession without changing the login.
    return this.authRevision === revision && this.snapshot.session?.userId === session?.userId;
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
    if (isLocalOnlyGuestAuthSession(session)) {
      this.patchSnapshot({ statusBannerText: EntryStrings.guestOfflineQuickMeetingBlocked() });
      return false;
    }
    this.activeMeetingIsDirectLiveKit = false;
    this.meetingJoinOpGen += 1;
    const opGen: number = this.meetingJoinOpGen;
    const authRevision: number = this.authRevision;
    this.pendingAdmissionMeetingId = '';
    let resolvedKey: string = key.trim();
    if (e2eeRequired && resolvedKey.length === 0 && this.snapshot.settings.presetE2eeKey.trim().length > 0) {
      resolvedKey = this.snapshot.settings.presetE2eeKey.trim();
    }
    if (e2eeRequired && resolvedKey.length === 0) {
      resolvedKey = await this.askForRoomKey(EntryStrings.startQuickMeeting());
      if (resolvedKey.length === 0 || opGen !== this.meetingJoinOpGen || !this.isMeetingLoginCurrent(session, authRevision)) {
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
        (rec: Record<string, Object>) => OpenMeetingJsonParsers.parseLiveKitCredentials(rec),
        '',
        e2eeRequired
      );
      if (!this.isMeetingLoginCurrent(session, authRevision)) return false;
      if (opGen !== this.meetingJoinOpGen) {
        if (res.ok && res.data !== null) {
          const lateMeetingId: string = res.data.meetingId.trim();
          if (lateMeetingId.length > 0 && !this.isSameMeetingActiveOrPending(lateMeetingId)) {
            this.notifyLeaveMeetingBestEffort(session, lateMeetingId);
          }
        }
        return false;
      }
      if (!res.ok || res.data === null) {
        this.patchSnapshot({ statusBannerText: res.errMsg });
        return false;
      }
      const entered: boolean = await this.enterMeetingWithCredentials(
        res.data,
        micOn,
        camOn,
        e2eeRequired,
        resolvedKey,
        opGen
      );
      if (opGen === this.meetingJoinOpGen && this.isMeetingLoginCurrent(session, authRevision) && !isGuestAuthSession(session)) {
        this.refreshProfileAndCatalog(this.authRevision).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'createImmediate.refreshCatalog', err);
        });
      }
      return entered;
    } finally {
      if (opGen === this.meetingJoinOpGen && this.isMeetingLoginCurrent(session, authRevision)) {
        this.patchSnapshot({ actionBusy: false });
      }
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
    if (isLocalOnlyGuestAuthSession(session)) {
      this.patchSnapshot({ statusBannerText: EntryStrings.guestOfflineQuickMeetingBlocked() });
      return false;
    }
    this.activeMeetingIsDirectLiveKit = false;
    this.meetingJoinOpGen += 1;
    const opGen: number = this.meetingJoinOpGen;
    const authRevision: number = this.authRevision;
    this.pendingAdmissionMeetingId = cleanCode;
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
      if (!this.isMeetingLoginCurrent(session, authRevision)) return false;
      if (opGen !== this.meetingJoinOpGen) {
        if (joinRes.ok) {
          const lateMeetingId: string =
            (joinRes.data !== null && joinRes.data.meetingId.trim().length > 0)
              ? joinRes.data.meetingId.trim()
              : cleanCode;
          if (lateMeetingId.length > 0 && !this.isSameMeetingActiveOrPending(lateMeetingId)) {
            this.notifyLeaveMeetingBestEffort(session, lateMeetingId);
          }
        }
        return false;
      }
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
        if (!this.isMeetingLoginCurrent(session, authRevision)) return false;
        if (opGen !== this.meetingJoinOpGen) {
          const lateMeetingId: string =
            (tokRes.ok && tokRes.data !== null && tokRes.data.meetingId.trim().length > 0)
              ? tokRes.data.meetingId.trim()
              : cleanCode;
          if (lateMeetingId.length > 0 && !this.isSameMeetingActiveOrPending(lateMeetingId)) {
            this.notifyLeaveMeetingBestEffort(session, lateMeetingId);
          }
          return false;
        }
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
        e2eeKey.trim(),
        opGen
      );
    } finally {
      if (opGen === this.meetingJoinOpGen && this.isMeetingLoginCurrent(session, authRevision)) {
        this.pendingAdmissionMeetingId = '';
        this.patchSnapshot({ actionBusy: false });
      }
    }
  }

  public async joinDirectLiveKit(
    livekitUrl: string,
    livekitToken: string,
    roomLabel: string,
    micOn: boolean,
    camOn: boolean,
    e2eeEnabled: boolean,
    e2eeKey: string
  ): Promise<boolean> {
    const session: AuthSession | null = this.snapshot.session;
    const cleanUrl: string = livekitUrl.trim();
    const cleanToken: string = livekitToken.trim();
    if (session === null || cleanUrl.length === 0 || cleanToken.length === 0) {
      return false;
    }
    const cleanRoom: string = roomLabel.trim().length > 0 ? roomLabel.trim() : 'livekit_room';
    this.meetingJoinOpGen += 1;
    const opGen: number = this.meetingJoinOpGen;
    this.pendingAdmissionMeetingId = '';
    this.activeMeetingIsDirectLiveKit = true;
    this.patchSnapshot({ actionBusy: true });
    try {
      const creds: LiveKitJoinCredentials = {
        meetingId: cleanRoom,
        meetingNumber: cleanRoom,
        title: cleanRoom,
        hostUserId: '',
        livekitUrl: cleanUrl,
        livekitToken: cleanToken,
        e2eeRequired: e2eeEnabled
      };
      const entered: boolean = await this.enterMeetingWithCredentials(
        creds,
        micOn,
        camOn,
        e2eeEnabled,
        e2eeKey.trim(),
        opGen
      );
      if (!entered && opGen === this.meetingJoinOpGen) {
        this.activeMeetingIsDirectLiveKit = false;
      }
      return entered;
    } finally {
      if (opGen === this.meetingJoinOpGen) {
        this.patchSnapshot({ actionBusy: false });
      }
    }
  }

  public async askForRoomKey(label: string): Promise<string> {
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
    e2eePassphrase: string,
    expectedOpGen: number = -1
  ): Promise<boolean> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null) {
      return false;
    }
    let opGen: number = expectedOpGen;
    if (opGen >= 0) {
      if (opGen !== this.meetingJoinOpGen) {
        return false;
      }
    } else {
      this.meetingJoinOpGen += 1;
      opGen = this.meetingJoinOpGen;
    }
    const authRevision: number = this.authRevision;
    const current = (): boolean => opGen === this.meetingJoinOpGen && this.isMeetingLoginCurrent(session, authRevision);
    if (creds.meetingId.trim().length === 0 || creds.livekitUrl.trim().length === 0 || creds.livekitToken.trim().length === 0) {
      this.patchSnapshot({ statusBannerText: AppStrings.get('meeting_credentials_incomplete') });
      return false;
    }
    if ((creds.e2eeRequired || e2eeEnabled) && !e2eePassphrase && this.snapshot.settings.presetE2eeKey.trim().length > 0) {
      e2eePassphrase = this.snapshot.settings.presetE2eeKey.trim();
    }
    if ((creds.e2eeRequired || e2eeEnabled) && !e2eePassphrase) {
      e2eePassphrase = await this.askForRoomKey(creds.title || creds.meetingId);
      if (!e2eePassphrase || !current()) {
        if (!e2eePassphrase && current()) {
          this.notifyLeaveMeetingBestEffort(session, creds.meetingId);
        }
        return false;
      }
    }
    let joined: boolean = false;
    try {
      if (this.callCoord.hasActiveOrSessionCall()) {
        this.callCoord.clearBeforeJoiningMeeting();
      }
      joined = await this.meetingEngine.joinMeeting({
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
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'enterMeeting.join', err as Object);
      if (current()) {
        this.notifyLeaveMeetingBestEffort(session, creds.meetingId);
        this.patchSnapshot({ statusBannerText: AppStrings.get(e2eeEnabled || creds.e2eeRequired ? 'error_encrypted_join' : 'error_media_join') });
      }
      return false;
    }
    if (!joined || !current()) {
      if (!joined && current()) {
        this.notifyLeaveMeetingBestEffort(session, creds.meetingId);
      }
      return false;
    }
    const micMuted: boolean = !this.meetingEngine.getState().micEnabled;
    await this.continuousTask.ensureStarted(
      creds.title.length > 0 ? creds.title : creds.meetingId,
      creds.meetingNumber.length > 0 ? creds.meetingNumber : 'In Meeting',
      camOn,
      micMuted
    );
    if (!current()) {
      if (!this.snapshot.inMeeting && !this.callCoord.hasActiveOrSessionCall()) {
        await this.continuousTask.stop();
      }
      return false;
    }
    this.lastMicTaskMuted = micMuted;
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
      activeRoute: AppSecondaryRoute.NONE,
      inMeeting: true,
      shareAutoLaunchNonce: consumeShareNonce > 0 ? consumeShareNonce : undefined
    });
    this.copilotCoord.resetForMeetingChange();
    this.startMeetingHostRefresh(creds.meetingId);
    this.syncMeetingAndCallPlatformState();
    return true;
  }

  private isSameMeetingActiveOrPending(meetingId: string): boolean {
    const cleanId: string = meetingId.trim();
    if (cleanId.length === 0) {
      return false;
    }
    if (this.pendingAdmissionMeetingId === cleanId) {
      return true;
    }
    if (this.snapshot.inMeeting) {
      const snapId: string = this.snapshot.meetingState.meetingId.trim();
      const liveId: string = this.meetingEngine.getState().meetingId.trim();
      if (snapId === cleanId || liveId === cleanId) {
        return true;
      }
    }
    return false;
  }

  private notifyLeaveMeetingBestEffort(session: AuthSession | null, meetingId: string): void {
    const cleanId: string = meetingId.trim();
    if (
      this.activeMeetingIsDirectLiveKit ||
      session === null ||
      isLocalOnlyGuestAuthSession(session) ||
      session.imToken.length === 0 ||
      cleanId.length === 0
    ) {
      return;
    }
    const leaveBody: Record<string, Object> = {};
    leaveBody['meetingID'] = cleanId;
    leaveBody['userID'] = session.userId;
    this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.LEAVE_MEETING,
      leaveBody,
      (_r: Record<string, Object>) => true
    ).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'leaveMeeting.bestEffort', err);
    });
  }

  public async leaveOrEndMeeting(endAllForRoom: boolean): Promise<void> {
    this.meetingJoinOpGen += 1;
    this.pendingAdmissionMeetingId = '';
    this.lastMeetingPipBindingSig = '';
    const liveStateId: string = this.meetingEngine.getState().meetingId;
    const snapId: string = this.snapshot.meetingState.meetingId;
    const callRoomId: string = this.snapshot.callSession !== null ? this.snapshot.callSession.roomName : '';
    const currentId: string = snapId.length > 0 ? snapId : (liveStateId.length > 0 ? liveStateId : callRoomId);
    const session: AuthSession | null = this.snapshot.session;
    const wasDirectCall: boolean = this.callCoord.hasActiveOrSessionCall();
    const wasDirectLiveKit: boolean = this.activeMeetingIsDirectLiveKit;
    const operation: number = this.meetingJoinOpGen;
    const authRevision: number = this.authRevision;
    let generation: number = this.meetingEngine.getRoomGeneration();
    const current = (): boolean => operation === this.meetingJoinOpGen && this.isMeetingLoginCurrent(session, authRevision) &&
      generation === this.meetingEngine.getRoomGeneration();
    if (wasDirectCall) {
      await this.callCoord.prepareLeaveForCall();
      if (!current()) return;
    }
    this.networkBoost.deactivate();
    this.stopMeetingHostRefresh();
    this.meetingVoiceOnlyMode = false;
    this.pipAndSubWindow.setOverlayState(null);
    this.pipAndSubWindow.setVideoTarget(null);
    ++this.annotationRequestRevision;
    await this.pipAndSubWindow.cleanupAll();
    if (!current()) return;
    await this.shareFloatingController.hide();
    if (!current()) return;
    this.activeMeetingIsDirectLiveKit = false;
    const leaving = this.meetingEngine.leaveMeeting(endAllForRoom ? 'host_ended' : 'user_left');
    generation = this.meetingEngine.getRoomGeneration();
    await leaving;
    if (!current()) return;
    if (
      !wasDirectLiveKit &&
      session !== null &&
      !isLocalOnlyGuestAuthSession(session) &&
      session.imToken.length > 0 &&
      currentId.length > 0
    ) {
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
      if (!current()) return;
      if (!isGuestAuthSession(session)) {
        this.refreshProfileAndCatalog(this.authRevision).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'leaveOrEnd.refreshCatalog', err);
        });
      }
    }

    await this.continuousTask.stop();
    if (!current()) return;
    this.pendingWirelessShareNonce = 0;
    this.lastShareElapsedMs = 0;
    this.viewportPageIndex = 0;
    this.copilotCoord.resetForMeetingChange();
    this.patchSnapshot({
      actionBusy: false,
      inMeeting: false,
      pipActive: false,
      landscapeShareRequested: false,
      shareAutoLaunchNonce: 0,
      callSession: wasDirectCall ? null : this.snapshot.callSession,
      callRoomHandle: wasDirectCall ? 0 : this.snapshot.callRoomHandle,
      activeRoute: AppSecondaryRoute.NONE,
      activeTab: 'home',
      viewportPageSyncPage: 0,
      viewportPageSyncPageSize: 0,
      viewportPageSyncLayoutMode: '',
      viewportPageSyncNonce: 0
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
  ): Promise<Record<string, Object> | null> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null) {
      return null;
    }
    if (isGuestAuthSession(session)) {
      this.patchSnapshot({ statusBannerText: EntryStrings.guestScheduleBlocked() });
      return null;
    }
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

    const body: Record<string, Object> = {};
    body['creatorUserID'] = session.userId;
    body['creatorDefinedMeetingInfo'] = creatorInfo;
    body['setting'] = setting;
    body['repeatInfo'] = this.scheduleRepeatInfo(repeatType);
    if (inviteeUserIds.length > 0) {
      body['inviteeUserIDs'] = inviteeUserIds;
    }

    return this.writeSchedule(OpenMeetingEndpoints.BOOK_MEETING, body, e2eeEnabled);
  }

  private scheduleRepeatInfo(repeatType: string): Record<string, Object> {
    const cleanRepeat: string = repeatType.trim().length > 0 ? repeatType.trim() : 'None';
    const repeatInfo: Record<string, Object> = {};
    repeatInfo['endDate'] = 0;
    repeatInfo['repeatTimes'] = 0;
    repeatInfo['repeatType'] = cleanRepeat;
    repeatInfo['uintType'] = '';
    repeatInfo['interval'] = cleanRepeat.toLowerCase() === 'none' ? 0 : 1;
    repeatInfo['repeatDaysOfWeek'] = [];
    return repeatInfo;
  }

  private async updateScheduledMeeting(meetingId: string, changes: ScheduledMeetingChanges): Promise<void> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null || meetingId.length === 0) {
      return;
    }
    const body: Record<string, Object> = {};
    body['meetingID'] = meetingId;
    body['updatingUserID'] = session.userId;
    if (changes.title !== undefined) {
      body['title'] = changes.title;
    }
    if (changes.startTimeMs !== undefined) {
      body['scheduledTime'] = Math.floor(changes.startTimeMs / 1000);
    }
    if (changes.durationMin !== undefined) {
      body['meetingDuration'] = changes.durationMin * 60;
    }
    if (changes.password !== undefined) {
      body['password'] = changes.password;
    }
    if (changes.repeatType !== undefined) {
      body['repeatInfo'] = this.scheduleRepeatInfo(changes.repeatType);
    }
    if (changes.inviteeUserIds !== undefined) {
      body['inviteeUserIDs'] = changes.inviteeUserIds;
    }

    await this.writeSchedule(OpenMeetingEndpoints.UPDATE_MEETING, body);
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
        const detailObj: Record<string, Object> | null = JsonFieldReader.obj(rec, 'meetingDetail');
        if (detailObj === null) return null;
        const parsed: ScheduledMeetingItem = OpenMeetingJsonParsers.parseScheduledMeeting(detailObj);
        if (parsed.meetingId.length === 0) return null;
        if (parsed.e2eeConfirmed === null) {
          const topConfirmed: boolean | null = JsonFieldReader.optBool(rec, 'e2eeRequired');
          if (topConfirmed !== null) {
            parsed.e2eeConfirmed = topConfirmed;
            parsed.e2eeEnabled = topConfirmed === true;
            parsed.e2eeRequired = topConfirmed === true;
          }
        }
        return parsed;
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
    if (session === null || session.imToken.length === 0 || isGuestAuthSession(session)) {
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

  public async updateUserPassword(currentPassword: string, newPassword: string): Promise<string> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null || session.imToken.length === 0) {
      return EntryStrings.guestAuthRequired();
    }
    const validation: number = BusinessNativeBridge.accountValidatePasswordUpdate(
      currentPassword,
      newPassword,
      newPassword
    );
    if (validation !== BusinessNativeBridge.PASSWORD_UPDATE_OK) {
      return EntryStrings.passwordUpdateFailed();
    }
    const body: Record<string, Object> = {};
    body['userID'] = session.userId;
    body['currentPassword'] = currentPassword;
    body['password'] = newPassword;
    const res = await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.USER_UPDATE_PASSWORD,
      body,
      (_r: Record<string, Object>) => true
    );
    if (!res.ok) {
      return res.errMsg.length > 0 ? res.errMsg : EntryStrings.passwordUpdateFailed();
    }
    const effect = BusinessNativeBridge.biometricPolicyOnServerRejection(
      CredentialRejectionV2.TERMINAL_PASSWORD_CHANGED
    );
    this.exitedFromError = true;
    this.isColdStartLogin = false;
    await this.executeLogoutFlow(
      AppStrings.get('session_kicked_password_changed'),
      effect.shouldRevokeServerToken,
      effect.shouldClearSavedCredentials,
      effect.shouldClearBiometricBinding,
      effect.shouldSetLockedByUser,
      effect.shouldUnbindPushToken
    );
    return '';
  }

  private async cancelScheduledMeeting(meetingId: string): Promise<boolean> {
    const session: AuthSession | null = this.snapshot.session;
    if (session === null || meetingId.length === 0) {
      return false;
    }
    const body: Record<string, Object> = {};
    body['meetingID'] = meetingId;
    body['userID'] = session.userId;
    body['endType'] = 0;
    return (await this.writeSchedule(OpenMeetingEndpoints.END_MEETING, body)) !== null;
  }

  // --- Contacts & OrgTree (delegated to ContactsDirectoryCoordinator) ---

  private async submitContactRequest(target: string, greeting: string): Promise<boolean> {
    const revision = this.authRevision;
    let sent = false;
    let alreadyPending = false;
    try {
      sent = await this.contactsCoord.sendFriendRequest(target, greeting);
      alreadyPending = !sent;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'submitContactRequest', err as Object);
    }
    if (revision !== this.authRevision) return false;
    this.patchSnapshot({
      statusBannerText: sent ? AppStrings.get('ch_friends_req_sent_toast') :
        alreadyPending ? AppStrings.getOr('ch_friends_req_pending', '已有待处理的好友申请，新留言未发送。',
          'A friend request is already pending. Your new message was not sent.') :
        AppStrings.getOr('ch_friends_req_failed', '好友申请提交失败，请重试。', 'Could not send the friend request. Try again.'),
      statusBannerNonce: this.snapshot.statusBannerNonce + 1
    });
    return sent;
  }

  public getContactsCallbacks(): ContactsCallbacks {
    if (this.cachedContactsCallbacks !== null) {
      return this.cachedContactsCallbacks;
    }
    this.cachedContactsCallbacks = {
      onSearchChange: (query: string) => {
        this.contactsCoord.handleContactSearch(query);
      },
      onRefresh: () => {
        this.contactsCoord.refreshContactsAndOrg(this.authRevision).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'contactsCb.refresh', err);
        });
      },
      onSendFriendRequest: (targetAccountOrId: string, remark: string) =>
        this.submitContactRequest(targetAccountOrId, remark),
      onRespondFriendRequest: (requestId: string, accept: boolean) => {
        this.contactsCoord.respondFriendRequest(requestId, accept).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'contactsCb.respondRequest', err);
        });
      },
      onToggleStarred: (userId: string, starred: boolean) => {
        this.contactsCoord.toggleStarredContact(userId, starred).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'contactsCb.toggleStarred', err);
        });
      },
      onUpdateRemark: (userId: string, remark: string) => {
        this.contactsCoord.updateContactRemark(userId, remark).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'contactsCb.updateRemark', err);
        });
      },
      onToggleOrgFolder: (deptId: string) => {
        this.contactsCoord.toggleOrgFolder(deptId);
      },
      onStartCall: (targetUserId: string, targetName: string, callType: CallType) => {
        this.startDirectCall(targetUserId, targetName, callType).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'contactsCb.startCall', err);
        });
      },
      onInviteToMeeting: (targetUserId: string) => {
        this.inviteContactToCurrentMeeting(targetUserId).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'contactsCb.inviteToMeeting', err);
        });
      },
      onRemoveContact: (userId: string) => {
        this.contactsCoord.removeContactRelation(userId).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'contactsCb.removeContact', err);
        });
      },
      onManageGroup: async (action: string, groupId: string, name: string): Promise<void> => {
        await this.contactsCoord.manageContactGroup(action, groupId, name);
      },
      onUpdateContactGroups: (userId: string, groupIds: Array<string>) => {
        this.contactsCoord.updateContactGroups(userId, groupIds).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'contactsCb.updateGroups', err);
        });
      },
      onLoadDeptMembers: (deptId: string, loadMore: boolean) => {
        this.contactsCoord.loadDeptMembersPage(deptId, loadMore).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'contactsCb.loadDeptMembers', err);
        });
      },
      onRemoteDirectorySearch: async (query: string): Promise<Array<ContactUser>> => {
        return this.contactsCoord.searchRemoteDirectory(query);
      },
      onVisibleContactsChanged: (visibleUserIds: Array<string>) => {
        const allIds: Array<string> = [];
        const friends: Array<ContactUser> = this.snapshot.directory.friends;
        for (let i: number = 0; i < friends.length; i++) {
          allIds.push(friends[i].userId);
        }
        this.contactsCoord.watchVisibleContacts(visibleUserIds, allIds);
      }
    };
    return this.cachedContactsCallbacks;
  }

  public watchVisibleContacts(viewportIds: Array<string>, fixedIds: Array<string> = []): void {
    this.contactsCoord.watchVisibleContacts(viewportIds, fixedIds);
  }

  private clearSessionTimers(): void {
    if (this.proactiveRefreshTimerId >= 0) {
      clearTimeout(this.proactiveRefreshTimerId);
      this.proactiveRefreshTimerId = -1;
    }
    if (this.sinceSeqFlushTimerId >= 0) {
      clearTimeout(this.sinceSeqFlushTimerId);
      this.sinceSeqFlushTimerId = -1;
    }
    this.contactsCoord.clearTimers();
    this.copilotCoord.clearTimers();
    this.stopMeetingHostRefresh();
  }

  private stopMeetingHostRefresh(): void {
    this.hostRefreshGeneration += 1;
    if (this.hostRefreshTimerId >= 0) {
      clearInterval(this.hostRefreshTimerId);
      this.hostRefreshTimerId = -1;
    }
  }

  private startMeetingHostRefresh(meetingId: string): void {
    this.stopMeetingHostRefresh();
    const cleanId: string = meetingId.trim();
    if (
      cleanId.length === 0 ||
      this.activeMeetingIsDirectLiveKit ||
      isLocalOnlyGuestAuthSession(this.snapshot.session)
    ) {
      return;
    }
    const pollGen: number = this.hostRefreshGeneration;
    const pollOnce = async (): Promise<void> => {
      if (pollGen !== this.hostRefreshGeneration) {
        return;
      }
      const session: AuthSession | null = this.snapshot.session;
      if (
        session === null ||
        session.imToken.length === 0 ||
        this.activeMeetingIsDirectLiveKit ||
        isLocalOnlyGuestAuthSession(session)
      ) {
        return;
      }
      if (this.snapshot.meetingState.meetingId !== cleanId && this.meetingEngine.getState().meetingId !== cleanId) {
        return;
      }
      const detail: ScheduledMeetingItem | null = await this.fetchMeetingDetail(cleanId);
      if (pollGen !== this.hostRefreshGeneration || detail === null) {
        return;
      }
      const resolvedHost: string = detail.hostUserId.trim();
      if (resolvedHost.length > 0) {
        this.meetingEngine.updateMeetingHost(cleanId, resolvedHost);
      }
    };
    pollOnce().catch((err: Object) => {
      CohavoraLogger.debug(LOG_TAG, 'hostRefresh.initial', CohavoraLogger.formatSafeError(err));
    });
    this.hostRefreshTimerId = setInterval(() => {
      pollOnce().catch((err: Object) => {
        CohavoraLogger.debug(LOG_TAG, 'hostRefresh.tick', CohavoraLogger.formatSafeError(err));
      });
    }, 4000);
  }

  public destroy(): void {
    this.clearSessionTimers();
    this.copilotCoord.destroy();
    this.callCoord.unregisterDeclineReceiver();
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
      this.flushPendingSinceSeq().catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'sinceSeqFlush.timer', err);
      });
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
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'flushPendingSinceSeq', err as Object);
    }
  }

  private static encodeInviteBase64(bytes: Uint8Array): string {
    return new util.Base64Helper().encodeToStringSync(bytes);
  }

  private static decodeInviteBase64(text: string): Uint8Array | null {
    if (text.length !== 44) {
      return null;
    }
    try {
      const helper: util.Base64Helper = new util.Base64Helper();
      const decoded: Uint8Array = helper.decodeSync(text);
      if (decoded.length !== 32 || helper.encodeToStringSync(decoded) !== text) {
        return null;
      }
      return decoded;
    } catch (_err) {
      return null;
    }
  }

  private async confirmOutgoingInviteKeyAsync(
    exchange: number,
    authRev: number,
    callId: string,
    meetingId: string,
    keyRoomSid: string,
    callerId: string,
    calleeId: string,
    expiresAtMs: number
  ): Promise<void> {
    try {
      const deadlineMs: number = expiresAtMs > 0 ? expiresAtMs : (Date.now() + 60000);
      while (
        authRev === this.authRevision &&
        Date.now() < deadlineMs &&
        this.snapshot.inMeeting &&
        this.snapshot.meetingState.meetingId === meetingId &&
        KernelNativeBridge.inviteKeyRoomSid(exchange) === keyRoomSid
      ) {
        const res: HttpApiResult<InviteKeySignal> = await this.httpClient.advanceInviteKey(callId, 'status');
        if (!res.ok || res.data === null) {
          return;
        }
        if (
          authRev !== this.authRevision ||
          !this.snapshot.inMeeting ||
          this.snapshot.meetingState.meetingId !== meetingId ||
          KernelNativeBridge.inviteKeyRoomSid(exchange) !== keyRoomSid
        ) {
          return;
        }
        const state: InviteKeySignal = res.data;
        if (state.step === 'offered') {
          await new Promise<void>((resolve: () => void) => setTimeout(resolve, 400));
          continue;
        }
        if (state.step === 'proved') {
          const peer: Uint8Array | null = AppSessionController.decodeInviteBase64(state.message);
          const peerProof: Uint8Array | null = AppSessionController.decodeInviteBase64(state.proof);
          const fields: Array<string> = [callId, meetingId, keyRoomSid, callerId, calleeId];
          const confirmation: Uint8Array | null = (peer !== null && peerProof !== null)
            ? KernelNativeBridge.inviteKeyRespond(exchange, fields, peer, peerProof)
            : null;
          if (confirmation !== null) {
            await this.httpClient.advanceInviteKey(
              callId,
              'confirm',
              '',
              AppSessionController.encodeInviteBase64(confirmation)
            );
          } else {
            await this.httpClient.advanceInviteKey(callId, 'deny');
          }
          return;
        }
        return;
      }
    } finally {
      KernelNativeBridge.destroyInviteKey(exchange);
    }
  }

  public async inviteContactToCurrentMeeting(
    targetUserId: string,
    mediaType: string = 'video'
  ): Promise<boolean> {
    const cleanTarget: string = targetUserId.trim();
    const meetingId: string = this.snapshot.meetingState.meetingId;
    if (!this.snapshot.inMeeting || meetingId.length === 0 || cleanTarget.length === 0) {
      return false;
    }
    const parsedMedia: CallType = parseCallTypeWire(mediaType);
    if (parsedMedia === CallType.UNKNOWN) {
      this.patchSnapshot({ statusBannerText: AppStrings.get('call_unsupported') });
      return false;
    }
    const cleanMedia: string = parsedMedia === CallType.AUDIO ? 'audio' : 'video';
    const encrypted: boolean = this.snapshot.meetingState.e2eeEnabled;
    const authRev: number = this.authRevision;
    let exchange: number = encrypted ? KernelNativeBridge.createInviteKey(this.meetingEngine.getRoomHandle(), null) : 0;
    try {
      if (encrypted && exchange <= 0) {
        this.patchSnapshot({ statusBannerText: AppStrings.get('invite_key_confirmation_failed') });
        return false;
      }
      const keyRoomSid: string = exchange > 0 ? KernelNativeBridge.inviteKeyRoomSid(exchange) : '';
      const offerBytes: Uint8Array | null = exchange > 0 ? KernelNativeBridge.inviteKeyMessage(exchange) : null;
      if (encrypted && (keyRoomSid.length === 0 || offerBytes === null)) {
        this.patchSnapshot({ statusBannerText: AppStrings.get('invite_key_confirmation_failed') });
        return false;
      }

      const body: Record<string, Object> = {};
      body['calleeUserID'] = cleanTarget;
      body['mode'] = 'meeting_invite';
      body['mediaType'] = cleanMedia;
      body['meetingID'] = meetingId;
      if (encrypted && offerBytes !== null) {
        body['e2eeRequired'] = true;
        body['keyOffer'] = AppSessionController.encodeInviteBase64(offerBytes);
        body['keyRoomSID'] = keyRoomSid;
      }

      const res = await this.httpClient.postJson<Record<string, Object>>(
        OpenMeetingEndpoints.CALL_START,
        body,
        (rec: Record<string, Object>) => rec
      );
      if (!res.ok || res.data === null) {
        return false;
      }
      const sessObj: Record<string, Object> | null = JsonFieldReader.obj(res.data, 'session');
      if (sessObj === null) {
        this.patchSnapshot({ statusBannerText: AppStrings.get('call_unsupported') });
        return false;
      }
      const respMode: string = JsonFieldReader.str(sessObj, 'mode');
      const respMedia: CallType = parseCallTypeWire(JsonFieldReader.str(sessObj, 'mediaType'));
      if ((respMode !== 'direct' && respMode !== 'meeting_invite') || respMedia === CallType.UNKNOWN) {
        this.patchSnapshot({ statusBannerText: AppStrings.get('call_unsupported') });
        return false;
      }
      if (exchange > 0) {
        const callId: string = JsonFieldReader.str(sessObj, 'callID');
        const respMeetingId: string = JsonFieldReader.str(sessObj, 'meetingID', meetingId);
        const respKeyRoomSid: string = JsonFieldReader.str(sessObj, 'keyRoomSID', keyRoomSid);
        const callerId: string = JsonFieldReader.str(
          sessObj,
          'callerUserID',
          this.snapshot.session !== null ? this.snapshot.session.userId : ''
        );
        const calleeId: string = JsonFieldReader.str(sessObj, 'calleeUserID', cleanTarget);
        const expiresAtMs: number = JsonFieldReader.num(sessObj, 'expiresAtMs', 0);
        if (callId.length > 0 && respKeyRoomSid.length > 0) {
          const handoffExchange: number = exchange;
          exchange = 0;
          this.confirmOutgoingInviteKeyAsync(
            handoffExchange,
            authRev,
            callId,
            respMeetingId,
            respKeyRoomSid,
            callerId,
            calleeId,
            expiresAtMs
          ).catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'inviteContact.confirmOutgoingKey', err);
          });
        }
      }
      return true;
    } finally {
      if (exchange > 0) {
        KernelNativeBridge.destroyInviteKey(exchange);
      }
    }
  }

  public async leaveActiveChannelVoiceIfNeeded(): Promise<void> {
    if (this.channelWorkspaceController.isVoiceActiveOrConnecting()) {
      await this.channelWorkspaceController.leaveActiveVoice(false, 600);
    }
    await this.channelTaskUpdate;
  }

  public async acceptIncomingCall(callId: string): Promise<void> {
    await this.leaveActiveChannelVoiceIfNeeded();
    await this.callCoord.acceptIncomingCall(callId);
  }

  public async declineIncomingCall(callId: string): Promise<void> {
    await this.callCoord.declineIncomingCall(callId);
  }

  public async hangupCall(): Promise<void> {
    await this.callCoord.hangupCall();
  }

  public toggleCallMic(): void {
    this.callCoord.toggleCallMic();
  }

  public toggleCallSpeaker(): void {
    this.callCoord.toggleCallSpeaker();
  }

  public toggleCallCamera(): void {
    this.callCoord.toggleCallCamera();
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
      this.pushStore.clearSyncedFingerprint().catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'stream.clearPushFp', err);
      });
      const rejV2: CredentialRejectionV2 = AuthRequestPolicy.classifyRejectionV2(401, 0, evt.reason);
      const notice: string = (
        rejV2 === CredentialRejectionV2.NONE ||
        rejV2 === CredentialRejectionV2.RECOVERABLE_ACCESS_EXPIRED ||
        rejV2 === CredentialRejectionV2.TRANSIENT_BACKEND_UNAVAILABLE
      )
        ? evt.reason
        : this.resolveRejectionMessage(rejV2, evt.reason);
      this.handleSessionRevoked(notice).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'stream.handleSessionRevoked', err);
      });
      return;
    }

    if (evt.kind === UserStreamEventKind.SESSION_DEVICES_CHANGED) {
      this.patchSnapshot({
        activeSessions: this.normalizeActiveSessions(evt.activeSessions ?? [], session.sessionId ?? '')
      });
      return;
    }

    if (this.callCoord.handleCallStreamEvent(evt, session)) {
      return;
    }

    if (evt.kind === UserStreamEventKind.HELLO) {
      this.pushStore.syncToServer(this.httpClient, session.userId, session.serverBaseUrl).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'streamHello.syncPush', err);
      });
      if (evt.activeSessions !== undefined) {
        this.patchSnapshot({
          activeSessions: this.normalizeActiveSessions(evt.activeSessions, session.sessionId ?? '')
        });
      }
      if (evt.syncResetRequired) {
        this.refreshProfileAndCatalog(this.authRevision).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'streamHello.refreshCatalog', err);
        });
        this.contactsCoord.refreshContactsAndOrg(this.authRevision).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'streamHello.refreshContacts', err);
        });
      }
      if (evt.callInvite !== null) {
        this.callCoord.presentIncomingCallInvite(evt.callInvite, evt.rawPayloadJson);
      }
      return;
    }

    if (evt.kind === UserStreamEventKind.PRESENCE_BATCH) {
      this.contactsCoord.handlePresenceBatch(evt);
      return;
    }

    if (
      evt.kind === UserStreamEventKind.CONTACT_RELATION_UPDATED ||
      evt.kind === UserStreamEventKind.CONTACT_REQUEST_RECEIVED ||
      evt.kind === UserStreamEventKind.CONTACT_REQUEST_HANDLED ||
      evt.kind === UserStreamEventKind.ORG_TREE_UPDATED
    ) {
      this.contactsCoord.refreshContactsAndOrg(this.authRevision).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'stream.refreshContacts', err);
      });
      return;
    }

    if (evt.kind === UserStreamEventKind.MEETING_INVITED) {
      this.refreshProfileAndCatalog(this.authRevision).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'stream.refreshCatalog', err);
      });
    }
  }

  // --- Settings & Diagnostics & Update ---

  public createSettingsCallbacks(onOpenVideoEffects: () => void): SettingsCallbacks {
    return {
      onOpenVideoEffects: onOpenVideoEffects,
      onToggleBiometric: (enabled: boolean): void => {
        this.toggleBiometricProtection(enabled).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'toggleBiometricProtection', err);
        });
      },
      onLogoutWithChoice: (choice: number): void => {
        this.logoutWithChoice(choice).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'logoutWithChoice', err);
        });
      },
      onSelectDenoiseMode: (mode: string): void => {
        this.selectAudioDenoiseMode(mode);
      },
      onImportChvpack: (sandboxPath: string, requireE2eeSignature: boolean): void => {
        this.importMediaChvpack(sandboxPath, requireE2eeSignature);
      },
      onRefreshMediaPluginCatalog: (): void => {
        this.refreshMediaPluginCatalog();
      },
      onSetMediaPluginActive: (pluginId: string, active: boolean): void => {
        this.setMediaPluginActive(pluginId, active);
      },
      onRefreshAudioDiagnostics: (): void => {
        this.refreshAudioDiagnostics();
      },
      onBackHandlerRegister: (fn: () => boolean): void => {
        this.registerSettingsBackHandler(fn);
      },
      onSubPageChanged: (inSubPage: boolean): void => {
        this.setSettingsInSubPage(inSubPage);
      },
      onGetLatestSettings: (): UserSettings => copyUserSettings(this.pendingSettings ?? this.snapshot.settings),
      onUpdateSettings: (mutator: (draft: UserSettings) => void) => {
        const next: UserSettings = copyUserSettings(this.pendingSettings ?? this.snapshot.settings);
        mutator(next);
        this.handleUpdateSettings(next).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.updateSettings', err);
        });
      },
      onSelectAppearance: (mode: AppearanceMode) => {
        const next: UserSettings = copyUserSettings(this.pendingSettings ?? this.snapshot.settings);
        next.appearanceMode = mode;
        this.handleUpdateSettings(next).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.selectAppearance', err);
        });
      },
      onCustomThemeStateChanged: (loaded: boolean, expectedSeq?: number) => {
        this.settingsStore.markCustomThemeState(loaded, expectedSeq);
        CohavoraTheme.syncEffectiveAppearanceMode();
        const palette = CohavoraTheme.currentPalette();
        EntryRuntimeBridge.updateSystemBarAppearance(this.snapshot.inMeeting || palette.isDark);
      },
      onEnsureCustomThemeRestored: () => {
        this.ensureCustomThemeRestoredAsync(this.snapshot.settings.visualEffectMode, true).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.ensureCustomTheme', err);
        });
      },
      onBeginCustomThemeMutation: (): number => {
        return this.settingsStore.beginCustomThemeMutation();
      },
      onGetCustomThemeRequestSeq: (): number => {
        return this.settingsStore.currentCustomThemeRequestSeq();
      },
      onSelectLanguage: (lang: AppLanguage) => {
        const next: UserSettings = copyUserSettings(this.pendingSettings ?? this.snapshot.settings);
        next.appLanguage = lang;
        this.handleUpdateSettings(next).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.selectLanguage', err);
        });
      },
      onLogout: () => {
        this.performLogout('').catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.logout', err);
        });
      },
      onFetchAiModels: async (endpoint: string, apiKey: string): Promise<string[]> => {
        return this.copilotCoord.fetchAiModels(endpoint, apiKey);
      },
      onCheckUpdate: () => {
        this.checkForUpdates().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.checkUpdate', err);
        });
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
      onUpdatePassword: async (
        currentPassword: string,
        newPassword: string
      ): Promise<string> => {
        return this.updateUserPassword(currentPassword, newPassword);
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
        this.triggerUpdateAction().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.triggerUpdate', err);
        });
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
        this.saveProfileSecret(scope, profileId, secret, policy).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.saveSecret', err);
        });
      },
      onClearProfileSecret: (scope: AiSettingsProfileScope, profileId: string) => {
        this.clearProfileSecret(scope, profileId).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.clearSecret', err);
        });
      },
      onChangeSecretPolicy: (
        scope: AiSettingsProfileScope,
        profileId: string,
        policy: AiSecretStoragePolicy
      ) => {
        this.changeSecretPolicy(scope, profileId, policy).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.changePolicy', err);
        });
      },
      onSelectProfile: (scope: AiSettingsProfileScope, id: string) => {
        this.selectProfile(scope, id).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.selectProfile', err);
        });
      },
      onCreateProfile: (scope: AiSettingsProfileScope) => {
        this.createProfile(scope).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.createProfile', err);
        });
      },
      onDuplicateProfile: (scope: AiSettingsProfileScope, id: string) => {
        this.duplicateProfile(scope, id).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.duplicateProfile', err);
        });
      },
      onDeleteProfile: (scope: AiSettingsProfileScope, id: string) => {
        this.deleteProfile(scope, id).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.deleteProfile', err);
        });
      },
      onProbeChat: (profile: AiAgentProfile, draftKey?: string) => {
        this.probeChatProfile(profile, draftKey).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.probeChat', err);
        });
      },
      onProbeSpeech: (endpointUrl: string, model: string, draftKey?: string) => {
        this.probeSpeechProfile(endpointUrl, model, draftKey).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.probeSpeech', err);
        });
      },
      onClearAiHistory: () => {
        return this.clearCurrentAccountAiHistory();
      },
      onNavigateBackToCaller: () => {
        if (this.snapshot.channelSettingsOverlayVisible) {
          this.closeChannelSettingsOverlay();
          return;
        }
        this.returnFromAiSettingsToCaller();
      },
      onConsumeNavRequest: () => {
        this.consumeSettingsNavRequest();
      },
      onRestartAppNow: () => {
        this.restartAppForWorkspaceModeSwitch().catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'settingsCb.restartAppNow', err);
        });
      }
    };
  }

  public openChannelSettingsOverlay(): void {
    this.patchSnapshot({
      channelSettingsOverlayVisible: true,
      settingsResetToRootNonce: this.snapshot.settingsResetToRootNonce + 1
    });
  }

  public closeChannelSettingsOverlay(): void {
    this.patchSnapshot({
      channelSettingsOverlayVisible: false,
      settingsInSubPage: false
    });
  }

  public getChannelHostCallbacks(): ChannelHostBridgeCallbacks {
    if (this.cachedChannelHostCallbacks !== null) {
      return this.cachedChannelHostCallbacks;
    }
    this.cachedChannelHostCallbacks = {
      onOpenSettings: () => {
        this.openChannelSettingsOverlay();
      },
      onStartDirectCall: (targetUserId: string, targetName: string, callType: CallType) => {
        this.startDirectCall(targetUserId, targetName, callType).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'channelCb.startDirectCall', err);
        });
      },
      hasActiveDirectCall: (): boolean => {
        return this.callCoord.hasActiveOrSessionCall() || this.snapshot.incomingBanner !== null;
      },
      onSendFriendRequest: (targetAccountOrId: string, greeting: string) =>
        this.submitContactRequest(targetAccountOrId, greeting),
      onRespondFriendRequest: (requestId: string, accept: boolean) => {
        this.contactsCoord.respondFriendRequest(requestId, accept).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'channelCb.respondFriendRequest', err);
        });
      },
      onRefreshContacts: () => {
        this.contactsCoord.refreshContactsAndOrg(this.authRevision).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'channelCb.refreshContacts', err);
        });
      },
      onToggleIntimateContact: async (targetUserId: string, intimate: boolean): Promise<boolean> => {
        const sess: AuthSession | null = this.snapshot.session;
        if (sess === null || sess.imToken.length === 0) {
          return false;
        }
        const res = await this.httpClient.upsertContactRelationFlags(
          sess.userId,
          targetUserId,
          intimate,
          undefined,
          undefined
        );
        if (res.ok) {
          await this.contactsCoord.refreshContactsAndOrg(this.authRevision);
        }
        return res.ok;
      },
      onToggleBlockedContact: async (targetUserId: string, blocked: boolean): Promise<boolean> => {
        const sess: AuthSession | null = this.snapshot.session;
        if (sess === null || sess.imToken.length === 0) {
          return false;
        }
        const res = await this.httpClient.upsertContactRelationFlags(
          sess.userId,
          targetUserId,
          undefined,
          blocked,
          undefined
        );
        if (res.ok) {
          await this.contactsCoord.refreshContactsAndOrg(this.authRevision);
        }
        return res.ok;
      },
      onSyncContinuousVoiceTask: (
        active: boolean,
        title: string,
        subtitle: string,
        hasVideoOrShare: boolean,
        micMuted: boolean
      ) => {
        const revision: number = ++this.channelTaskRevision;
        this.channelTaskUpdate = this.channelTaskUpdate.then(async (): Promise<void> => {
          if (revision !== this.channelTaskRevision || this.callCoord.hasActiveOrSessionCall()) return;
          if (!active) {
            this.networkBoost.deactivate();
            await this.continuousTask.stop();
            return;
          }
          this.networkBoost.activate(hasVideoOrShare, (_pathChanged: boolean) => {
            if (this.snapshot.session !== null && this.snapshot.session.imToken.length > 0) {
              this.eventStream.reconnectNow();
            }
          });
          await this.continuousTask.setMicrophoneMuted(micMuted);
          if (revision === this.channelTaskRevision) {
            await this.continuousTask.ensureStarted(title, subtitle, hasVideoOrShare, micMuted);
          }
        }).catch((err: Object): void => {
          CohavoraLogger.debug(LOG_TAG, 'channelCb.syncContinuousTask', CohavoraLogger.formatSafeError(err));
        });
      },
      onShowToast: (message: string) => {
        if (message.trim().length > 0) {
          this.patchSnapshot({
            statusBannerText: message.trim(),
            statusBannerNonce: this.snapshot.statusBannerNonce + 1
          });
        }
      }
    };
    return this.cachedChannelHostCallbacks;
  }

  /**
   * HarmonyOS API 20 safe self-restart sequence:
   * 1. Save & explicitly flush Preferences to disk (onDestroy is NOT called on restartApp).
   * 2. Explicitly drain and close MeetingRoomEngine, MeetingContinuousTask, and UserEventStreamClient.
   * 3. Invoke applicationContext.restartApp({ bundleName: 'com.cohavora.app', abilityName: 'EntryAbility' })
   *    and handle 16000053 / 16000064 gracefully.
   */
  public async restartAppForWorkspaceModeSwitch(): Promise<void> {
    if (this.snapshot.workspaceRestartBusy) {
      return;
    }
    this.patchSnapshot({
      workspaceRestartBusy: true,
      workspaceRestartError: ''
    });

    try {
      await this.settingsStore.save(this.pendingSettings ?? this.snapshot.settings);
      await this.settingsStore.flushNow();
      await this.hostPrefs.flush();
    } catch (flushErr) {
      CohavoraLogger.warn(LOG_TAG, 'restartApp.flushPrefs', flushErr as Object);
    }

    try {
      await this.channelWorkspaceController.drainActiveVoiceBeforeAppRestart(600);
    } catch (_vErr) {
    }
    this.networkBoost.deactivate();
    this.eventStream.stop();
    try {
      await this.meetingEngine.leaveMeeting('workspace_mode_restart');
    } catch (_mErr) {
    }
    try {
      await this.hangupCall();
    } catch (_cErr) {
    }
    try {
      await this.continuousTask.stop();
    } catch (_tErr) {
    }
    try {
      ++this.annotationRequestRevision;
      await this.pipAndSubWindow.cleanupAll();
    } catch (_pErr) {
    }
    try {
      await this.shareFloatingController.hide();
    } catch (_sErr) {
    }

    const want: Want = {
      bundleName: 'com.cohavora.app',
      abilityName: 'EntryAbility'
    };
    try {
      this.context.getApplicationContext().restartApp(want);
    } catch (err) {
      const bErr = err as BusinessError;
      const errCode: number = typeof bErr.code === 'number' ? bErr.code : 0;
      let friendlyMsg: string = '';
      if (errCode === 16000064) {
        friendlyMsg = AppStrings.get('settings_ws_restart_err_cooldown');
      } else if (errCode === 16000053) {
        friendlyMsg = AppStrings.get('settings_ws_restart_err_background');
      } else {
        friendlyMsg = AppStrings.format(
          'settings_ws_restart_err_generic',
          CohavoraLogger.formatSafeError(err as Object)
        );
      }
      CohavoraLogger.warn(LOG_TAG, 'restartApp.rejected', err as Object);

      const sess: AuthSession | null = this.snapshot.session;
      if (sess !== null && sess.imToken.length > 0 && !isLocalOnlyGuestAuthSession(sess)) {
        this.eventStream.start(sess.serverBaseUrl, sess.imToken, this.lastFlushedSinceSeq, this.authRevision);
      }

      this.patchSnapshot({
        workspaceRestartBusy: false,
        workspaceRestartError: friendlyMsg,
        statusBannerText: friendlyMsg,
        statusBannerNonce: this.snapshot.statusBannerNonce + 1
      });
    }
  }

  private async handleUpdateSettings(settings: UserSettings): Promise<void> {
    const next = copyUserSettings(settings);
    this.pendingSettings = next;
    try {
      await this.settingsStore.save(next);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'handleUpdateSettings.save', err as Object);
      if (this.pendingSettings !== next) return;
      const confirmed = this.confirmedSettings;
      this.pendingSettings = null;
      this.confirmedSettings = null;
      if (confirmed !== null) this.publishSettings(confirmed);
      this.patchSnapshot({ statusBannerText: AppStrings.get('storage_credential_save_failed') });
      return;
    }
    if (this.pendingSettings !== next) {
      this.confirmedSettings = next;
      return;
    }
    this.pendingSettings = null;
    this.confirmedSettings = null;
    this.publishSettings(next);
  }

  private publishSettings(next: UserSettings): void {
    const pendingRestart: boolean = BusinessNativeBridge.workspaceModeNeedsRestart(
      workspaceModeToNativeCode(this.frozenActiveWorkspaceMode),
      workspaceModeToNativeCode(next.workspaceMode)
    );
    this.runSnapshotBatch(() => {
      this.patchSnapshot({
        settings: next,
        workspaceModeRestartPending: pendingRestart,
        workspaceRestartError: pendingRestart ? this.snapshot.workspaceRestartError : ''
      });
      this.httpClient.configureEndpoint(next.serverUrl, next.allowHttpCleartext);
      this.copilotCoord.setChatMode(next.aiChatMode);
      this.copilotCoord.syncSecretAndEngineSettings(next);
      this.applySettingsSideEffects(next);
    });
    if (this.snapshot.inMeeting || this.snapshot.callSession !== null) {
      this.syncMeetingAndCallPlatformState();
    }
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
      this.meetingEngine.updateMeetingHost(meetingId, cleanTarget);
      await this.refreshProfileAndCatalog(this.authRevision);
    }
  }

  public getRemoteControlState(): RemoteControlSessionState {
    return this.meetingEngine.getRemoteControlState();
  }

  public getRemoteControlStatusNotice(): string {
    return this.meetingEngine.getRemoteControlStatusNotice();
  }

  public requestRemoteControl(): void {
    this.meetingEngine.requestRemoteControl();
  }

  public releaseRemoteControl(): void {
    this.meetingEngine.releaseRemoteControl();
  }

  public sendRemoteControlTap(nx: number, ny: number, button: number = 1): boolean {
    return this.meetingEngine.sendRemoteControlTap(nx, ny, button);
  }

  public sendRemoteControlScroll(nx: number, ny: number, delta: number): boolean {
    return this.meetingEngine.sendRemoteControlScroll(nx, ny, delta);
  }

  public sendRemoteControlMove(nx: number, ny: number): boolean {
    return this.meetingEngine.sendRemoteControlMove(nx, ny);
  }

  public sendRemoteControlButton(nx: number, ny: number, button: number, down: boolean): boolean {
    return this.meetingEngine.sendRemoteControlButton(nx, ny, button, down);
  }

  public sendRemoteControlKey(code: number, down: boolean, extended: boolean = false): boolean {
    return this.meetingEngine.sendRemoteControlKey(code, down, extended);
  }

  public selectAudioDenoiseMode(mode: string): void {
    this.meetingEngine.ensureMediaEffectsRuntimeBound();
    const ctrl: MediaEffectsController = this.meetingEngine.getMediaEffectsController();
    const clean: string = mode.trim().toLowerCase();
    let modeEnum: AudioDenoiseModeUi = AudioDenoiseModeUi.GTCRN;
    if (clean === 'off') {
      modeEnum = AudioDenoiseModeUi.OFF;
    } else if (clean === 'rnnoise') {
      modeEnum = AudioDenoiseModeUi.RNNOISE;
    } else if (clean === 'plugin') {
      modeEnum = AudioDenoiseModeUi.PLUGIN;
    }
    ctrl.setAudioDenoiseMode(modeEnum);
  }

  public importMediaChvpack(sandboxPath: string, requireE2eeSignature: boolean): void {
    this.meetingEngine.ensureMediaEffectsRuntimeBound();
    this.meetingEngine.getMediaEffectsController().importChvpack(sandboxPath, requireE2eeSignature);
  }

  public refreshMediaPluginCatalog(): void {
    this.meetingEngine.ensureMediaEffectsRuntimeBound();
    this.meetingEngine.getMediaEffectsController().refreshCatalog();
  }

  public setMediaPluginActive(pluginId: string, active: boolean): void {
    this.meetingEngine.ensureMediaEffectsRuntimeBound();
    this.meetingEngine.getMediaEffectsController().setPluginActive(pluginId, active);
  }

  public refreshAudioDiagnostics(): void {
    this.meetingEngine.getMediaEffectsController().refreshAudioDiagnostics();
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
      .catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'shareFloating.syncNotif', err);
      });
  }

  private exportRedactedDiagnostics(): void {
    const crashRecords = new CrashEvidenceStore(this.context).loadRecent();
    const report: string = DiagnosticsSupport.buildRedactedReport(
      this.snapshot.settings.serverUrl,
      this.snapshot.meetingState.meetingId,
      this.meetingEngine.getLatestQos(),
      crashRecords
    );
    const fileName: string = `cohavora_diagnostics_${Date.now()}.txt`;
    OhosFileExporter.saveTextWithPicker(this.context, fileName, report).then((savedUri: string) => {
      if (savedUri.length > 0) {
        this.patchSnapshot({
          statusBannerText: EntryStrings.diagnosticsExported()
        });
        return;
      }
      this.writeDiagnosticsCacheFallback(report);
    }).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'exportRedactedDiagnostics', err);
      this.writeDiagnosticsCacheFallback(report);
    });
  }

  private writeDiagnosticsCacheFallback(report: string): void {
    const fallbackPath: string = `${this.context.cacheDir}/cohavora_diagnostics_latest.txt`;
    try {
      const encoder: util.TextEncoder = new util.TextEncoder('utf-8');
      const bytes: Uint8Array = encoder.encodeInto(report);
      const ab: ArrayBuffer = new ArrayBuffer(bytes.byteLength);
      new Uint8Array(ab).set(bytes);
      const file: fs.File = fs.openSync(
        fallbackPath,
        fs.OpenMode.READ_WRITE | fs.OpenMode.CREATE | fs.OpenMode.TRUNC
      );
      try {
        fs.writeSync(file.fd, ab);
      } finally {
        fs.closeSync(file);
      }
    } catch (ioErr) {
      CohavoraLogger.warn(LOG_TAG, 'exportDiagnosticsFallbackWrite', ioErr as Object);
    }
    OhosFileExporter.copyTextToClipboard(report).catch(() => false);
    this.patchSnapshot({
      statusBannerText: EntryStrings.diagnosticsSavedCacheFallback()
    });
  }

  // --- Platform Sync ---

  private resolveMeetingPipTarget(s: SessionUiSnapshot): PipVideoTarget | null {
    return this.resolveMeetingPipTargetFromState(s.meetingState, s.settings);
  }

  private resolveMeetingPipTargetFromState(m: MeetingUiState, settings: UserSettings): PipVideoTarget | null {
    const roomHandle: number = this.meetingEngine.getRoomHandle();
    const localId: string = m.localIdentity.trim();
    const shareId: string = m.activeShareParticipantId.trim();
    const shareSid: string = m.activeShareTrackSid.trim();
    if (roomHandle > 0 && shareId.length > 0 && shareId !== localId && shareSid.length > 0) {
      return {
        roomHandle: roomHandle,
        participantIdentity: shareId,
        trackSid: shareSid,
        trackSource: KernelTrackSource.SCREEN_SHARE,
        isLocalCamera: false,
        mirrorHorizontal: false,
        isSecure: m.e2eeEnabled
      };
    }
    if (this.meetingVoiceOnlyMode) {
      return null;
    }
    const participants: Array<ParticipantUiState> = m.participants;
    let chosenRemote: ParticipantUiState | null = null;
    if (roomHandle > 0) {
      for (let i: number = 0; i < participants.length; i++) {
        const p: ParticipantUiState = participants[i];
        if (!p.isLocal && p.identity !== localId && p.isSpeaking && p.cameraEnabled && p.identity !== shareId) {
          chosenRemote = p;
          break;
        }
      }
      if (chosenRemote === null) {
        const preferredId: string = m.spotlightParticipantId.trim().length > 0
          ? m.spotlightParticipantId.trim()
          : m.pinnedParticipantId.trim();
        if (preferredId.length > 0 && preferredId !== localId) {
          for (let i: number = 0; i < participants.length; i++) {
            const p: ParticipantUiState = participants[i];
            if (!p.isLocal && p.identity === preferredId && p.cameraEnabled) {
              chosenRemote = p;
              break;
            }
          }
        }
      }
      if (chosenRemote === null) {
        for (let i: number = 0; i < participants.length; i++) {
          const p: ParticipantUiState = participants[i];
          if (!p.isLocal && p.identity !== localId && p.cameraEnabled) {
            chosenRemote = p;
            break;
          }
        }
      }
    }
    if (chosenRemote !== null) {
      return {
        roomHandle: roomHandle,
        participantIdentity: chosenRemote.identity,
        trackSid: chosenRemote.cameraTrackSid,
        trackSource: KernelTrackSource.CAMERA,
        isLocalCamera: false,
        mirrorHorizontal: false,
        isSecure: m.e2eeEnabled
      };
    }
    if (m.cameraEnabled) {
      let localTrackSid: string = '';
      for (let i: number = 0; i < participants.length; i++) {
        const p: ParticipantUiState = participants[i];
        if (p.isLocal || (localId.length > 0 && p.identity === localId)) {
          localTrackSid = p.cameraTrackSid;
          break;
        }
      }
      return {
        roomHandle: roomHandle,
        participantIdentity: localId.length > 0 ? localId : '__local_camera__',
        trackSid: localTrackSid,
        trackSource: KernelTrackSource.CAMERA,
        isLocalCamera: true,
        mirrorHorizontal: settings.mirrorLocalCamera && m.frontCamera,
        isSecure: m.e2eeEnabled
      };
    }
    return null;
  }

  private computeMeetingPipBindingSignature(m: MeetingUiState): string {
    const roomHandle: number = this.meetingEngine.getRoomHandle();
    const localId: string = m.localIdentity.trim();
    const shareId: string = m.activeShareParticipantId.trim();
    const pinnedId: string = m.pinnedParticipantId.trim();
    const spotlightId: string = m.spotlightParticipantId.trim();
    const preferredId: string = spotlightId.length > 0 ? spotlightId : pinnedId;
    let speakingCamTarget: ParticipantUiState | null = null;
    let preferredCamTarget: ParticipantUiState | null = null;
    let firstRemoteCamTarget: ParticipantUiState | null = null;
    let localParticipant: ParticipantUiState | null = null;
    let shareParticipant: ParticipantUiState | null = null;
    let pinnedParticipant: ParticipantUiState | null = null;
    let spotlightParticipant: ParticipantUiState | null = null;
    let firstSpeakingAny: ParticipantUiState | null = null;
    let firstRemoteAny: ParticipantUiState | null = null;
    const participants: Array<ParticipantUiState> = m.participants;
    for (let i: number = 0; i < participants.length; i++) {
      const p: ParticipantUiState = participants[i];
      if (shareId.length > 0 && p.identity === shareId) {
        shareParticipant = p;
      }
      if (pinnedId.length > 0 && p.identity === pinnedId) {
        pinnedParticipant = p;
      }
      if (spotlightId.length > 0 && p.identity === spotlightId) {
        spotlightParticipant = p;
      }
      if (p.isSpeaking && firstSpeakingAny === null) {
        firstSpeakingAny = p;
      }
      if (p.isLocal || (localId.length > 0 && p.identity === localId)) {
        if (localParticipant === null) {
          localParticipant = p;
        }
        continue;
      }
      if (firstRemoteAny === null) {
        firstRemoteAny = p;
      }
      if (p.isSpeaking && p.cameraEnabled && p.identity !== shareId && speakingCamTarget === null) {
        speakingCamTarget = p;
      }
      if (preferredId.length > 0 && p.identity === preferredId && p.cameraEnabled && preferredCamTarget === null) {
        preferredCamTarget = p;
      }
      if (p.cameraEnabled && firstRemoteCamTarget === null) {
        firstRemoteCamTarget = p;
      }
    }
    const chosenRemote: ParticipantUiState | null = roomHandle > 0
      ? (speakingCamTarget !== null
          ? speakingCamTarget
          : (preferredCamTarget !== null ? preferredCamTarget : firstRemoteCamTarget))
      : null;
    let overlayChosen: ParticipantUiState | null = null;
    if (shareId.length > 0 && m.activeShareTrackSid.length > 0 && roomHandle > 0) {
      overlayChosen = shareParticipant;
    } else if (chosenRemote !== null) {
      overlayChosen = chosenRemote;
    } else if (m.cameraEnabled) {
      overlayChosen = localParticipant;
    }
    if (overlayChosen === null) {
      overlayChosen = pinnedParticipant !== null
        ? pinnedParticipant
        : (spotlightParticipant !== null
            ? spotlightParticipant
            : (firstSpeakingAny !== null
                ? firstSpeakingAny
                : (firstRemoteAny !== null
                    ? firstRemoteAny
                    : (localParticipant !== null ? localParticipant : (participants.length > 0 ? participants[0] : null)))));
    }
    const localTrackSid: string = localParticipant !== null ? localParticipant.cameraTrackSid : '';
    const remoteSig: string = chosenRemote !== null
      ? `${chosenRemote.identity}:${chosenRemote.cameraTrackSid}:${chosenRemote.isSpeaking ? 1 : 0}`
      : 'none';
    const overlaySig: string = overlayChosen !== null
      ? `${overlayChosen.identity}:${overlayChosen.displayName}:${overlayChosen.faceUrl}:` +
        `${overlayChosen.micMuted ? 1 : 0}:${overlayChosen.isSpeaking ? 1 : 0}`
      : 'none';
    const mirror: number = this.snapshot.settings.mirrorLocalCamera ? 1 : 0;
    const accent: string = CohavoraTheme.currentPalette().accent;
    return `${roomHandle}|${m.connected ? 1 : 0}|${m.reconnecting ? 1 : 0}|${m.screenShareEnabled ? 1 : 0}|` +
      `${shareId}|${m.activeShareTrackSid}|${m.cameraEnabled ? 1 : 0}|${m.frontCamera ? 1 : 0}|` +
      `${localTrackSid}|${m.micEnabled ? 1 : 0}|${m.e2eeEnabled ? 1 : 0}|${this.meetingVoiceOnlyMode ? 1 : 0}|` +
      `${mirror}|${accent}|${participants.length}|${remoteSig}|${overlaySig}`;
  }

  private resolveMeetingPipOverlayFromState(
    m: MeetingUiState,
    target: PipVideoTarget | null
  ): PipOverlayState {
    const participants: Array<ParticipantUiState> = m.participants;
    const localId: string = m.localIdentity.trim();
    let chosen: ParticipantUiState | null = null;
    if (target !== null) {
      if (target.isLocalCamera) {
        for (let i: number = 0; i < participants.length; i++) {
          const p: ParticipantUiState = participants[i];
          if (p.isLocal || (localId.length > 0 && p.identity === localId)) {
            chosen = p;
            break;
          }
        }
      } else if (target.participantIdentity.length > 0) {
        for (let i: number = 0; i < participants.length; i++) {
          if (participants[i].identity === target.participantIdentity) {
            chosen = participants[i];
            break;
          }
        }
      }
    }
    if (chosen === null && participants.length > 0) {
      const pinnedId: string = m.pinnedParticipantId.trim();
      if (pinnedId.length > 0) {
        for (let i: number = 0; i < participants.length; i++) {
          if (participants[i].identity === pinnedId) {
            chosen = participants[i];
            break;
          }
        }
      }
      if (chosen === null) {
        const spotlightId: string = m.spotlightParticipantId.trim();
        if (spotlightId.length > 0) {
          for (let i: number = 0; i < participants.length; i++) {
            if (participants[i].identity === spotlightId) {
              chosen = participants[i];
              break;
            }
          }
        }
      }
      if (chosen === null) {
        for (let i: number = 0; i < participants.length; i++) {
          if (participants[i].isSpeaking) {
            chosen = participants[i];
            break;
          }
        }
      }
      if (chosen === null) {
        for (let i: number = 0; i < participants.length; i++) {
          if (!participants[i].isLocal) {
            chosen = participants[i];
            break;
          }
        }
      }
      if (chosen === null) {
        for (let i: number = 0; i < participants.length; i++) {
          const p: ParticipantUiState = participants[i];
          if (p.isLocal || (localId.length > 0 && p.identity === localId)) {
            chosen = p;
            break;
          }
        }
      }
      if (chosen === null) {
        chosen = participants[0];
      }
    }
    const isLocal: boolean = chosen !== null
      ? (chosen.isLocal || (localId.length > 0 && chosen.identity === localId))
      : false;
    let rawName: string = chosen !== null ? chosen.displayName.trim() : '';
    if (rawName.length === 0 && isLocal && this.snapshot.profile !== null) {
      rawName = this.snapshot.profile.nickname.trim();
    }
    if (rawName.length === 0 && chosen !== null) {
      rawName = chosen.identity.trim();
    }
    if (rawName.length === 0) {
      rawName = m.title.trim().length > 0
        ? m.title.trim()
        : (m.meetingNumber.trim().length > 0 ? m.meetingNumber.trim() : EntryStrings.appName());
    }
    const faceUrl: string = chosen !== null ? chosen.faceUrl.trim() : '';
    const micMuted: boolean = isLocal
      ? !m.micEnabled
      : (chosen !== null ? chosen.micMuted : !m.micEnabled);
    const isSpeaking: boolean = chosen !== null ? (chosen.isSpeaking && !micMuted) : false;
    let statusText: string = EntryStrings.pipStatusCameraOff();
    let statusHighlight: boolean = false;
    if (m.screenShareEnabled) {
      statusText = EntryStrings.pipStatusSharing();
      statusHighlight = true;
    } else if (this.meetingVoiceOnlyMode) {
      statusText = EntryStrings.pipStatusVoiceOnly();
      statusHighlight = true;
    } else if (target !== null) {
      statusText = EntryStrings.pipStatusConnectingVideo();
      statusHighlight = false;
    } else if (isSpeaking) {
      statusText = EntryStrings.pipStatusSpeaking();
      statusHighlight = true;
    }
    return {
      displayName: EntryStrings.pipParticipantLabel(rawName, isLocal),
      faceUrl: faceUrl,
      statusText: statusText,
      micMuted: micMuted,
      isSpeaking: isSpeaking,
      accentColor: CohavoraTheme.currentPalette().accent,
      statusHighlight: statusHighlight
    };
  }

  private resolveCallPipOverlay(s: SessionUiSnapshot, target: PipVideoTarget | null): PipOverlayState {
    const call: CallSession | null = s.callSession;
    const rawName: string = call !== null
      ? (call.peerNickname.trim().length > 0 ? call.peerNickname.trim() : call.peerUserId.trim())
      : EntryStrings.appName();
    return {
      displayName: rawName.length > 0 ? rawName : EntryStrings.appName(),
      faceUrl: call !== null ? call.peerFaceUrl.trim() : '',
      statusText: target !== null ? EntryStrings.pipStatusConnectingVideo() : EntryStrings.callConnected(),
      micMuted: !s.callMicOn,
      isSpeaking: false,
      accentColor: CohavoraTheme.currentPalette().accent,
      statusHighlight: false
    };
  }

  private resolveCallPipTarget(s: SessionUiSnapshot): PipVideoTarget | null {
    if (s.callSession === null) {
      return null;
    }
    const live: MeetingUiState = this.meetingEngine.getState();
    const isSecure: boolean = live.e2eeEnabled || s.callSession.e2eeRequired;
    const peerId: string = s.callSession.peerUserId.trim();
    if (s.callRoomHandle > 0 && peerId.length > 0) {
      let peerCamEnabled: boolean = false;
      let peerTrackSid: string = '';
      for (let i: number = 0; i < live.participants.length; i++) {
        const p: ParticipantUiState = live.participants[i];
        if (!p.isLocal && p.identity === peerId) {
          peerCamEnabled = p.cameraEnabled;
          peerTrackSid = p.cameraTrackSid;
          break;
        }
      }
      if (peerCamEnabled) {
        return {
          roomHandle: s.callRoomHandle,
          participantIdentity: peerId,
          trackSid: peerTrackSid,
          trackSource: KernelTrackSource.CAMERA,
          isLocalCamera: false,
          mirrorHorizontal: false,
          isSecure: isSecure
        };
      }
    }
    if (s.callCamOn) {
      return {
        roomHandle: s.callRoomHandle,
        participantIdentity: '__local_camera__',
        trackSid: '',
        trackSource: KernelTrackSource.CAMERA,
        isLocalCamera: true,
        mirrorHorizontal: s.settings.mirrorLocalCamera && live.frontCamera,
        isSecure: isSecure
      };
    }
    return null;
  }

  public syncMeetingAndCallPlatformState(): void {
    const s: SessionUiSnapshot = this.snapshot;
    const shareActive: boolean = s.meetingState.screenShareEnabled || s.meetingState.activeShareParticipantId.length > 0;
    const suppressedByShare: boolean = s.meetingState.screenShareEnabled && s.shareOptions.callProtection;

    const outgoingRinging: boolean =
      s.callSession !== null && s.callSession.phase === CallPhase.OUTGOING_RINGING;
    this.callCoord.syncIncomingCallUiAsync(s.incomingBanner, outgoingRinging, suppressedByShare).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'syncIncomingCallUi', err);
    });

    const keepScreenOn: boolean =
      (s.inMeeting && s.settings.keepScreenOnInMeeting) ||
      (s.callSession !== null && s.callSession.phase === CallPhase.CONNECTED);
    EntryRuntimeBridge.setKeepScreenOn(keepScreenOn);
    EntryRuntimeBridge.setPrivacyMode(s.meetingState.screenShareEnabled && s.shareOptions.privacyMode);

    const targetOrient: MeetingWindowOrientationMode = MeetingOrientationPolicy.resolveOrientation(
      s.inMeeting,
      shareActive,
      s.landscapeShareRequested
    );
    EntryRuntimeBridge.applyOrientationMode(targetOrient);
    EntryRuntimeBridge.setSystemBarVisible(
      targetOrient !== MeetingWindowOrientationMode.LANDSCAPE_IMMERSIVE
    );

    const palette = CohavoraTheme.currentPalette();
    EntryRuntimeBridge.updateSystemBarAppearance(s.inMeeting || palette.isDark);

    const directCallConnected: boolean =
      s.callSession !== null && s.callSession.phase === CallPhase.CONNECTED;
    if (s.inMeeting && s.meetingState.connected) {
      const micMuted: boolean = !s.meetingState.micEnabled;
      const isVideoMode: boolean =
        s.meetingState.cameraEnabled || s.meetingState.screenShareEnabled || shareActive;
      if (this.lastMicTaskMuted !== micMuted) {
        this.lastMicTaskMuted = micMuted;
        this.continuousTask.setMicrophoneMuted(micMuted).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'task.setMicMuted', err);
        });
      }
      if (this.lastShareTaskActive !== s.meetingState.screenShareEnabled) {
        this.lastShareTaskActive = s.meetingState.screenShareEnabled;
        this.continuousTask.setScreenShareTaskActive(s.meetingState.screenShareEnabled).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'task.setShareActive', err);
        });
      }
      this.continuousTask.updateMetadata(
        s.meetingState.title.length > 0 ? s.meetingState.title : s.meetingState.meetingId,
        `${s.meetingState.participants.length} participants`,
        s.meetingState.micEnabled,
        isVideoMode
      ).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'task.updateMetadata', err);
      });
      this.networkBoost.updateMode(isVideoMode);
      const hasRemoteShare: boolean =
        s.meetingState.activeShareParticipantId.trim().length > 0 &&
        s.meetingState.activeShareParticipantId.trim() !== s.meetingState.localIdentity.trim();
      const pipTarget: PipVideoTarget | null = this.resolveMeetingPipTarget(s);
      this.lastMeetingPipBindingSig = this.computeMeetingPipBindingSignature(s.meetingState);
      this.pipAndSubWindow.setOverlayState(
        this.resolveMeetingPipOverlayFromState(s.meetingState, pipTarget)
      );
      this.pipAndSubWindow.setVideoTarget(pipTarget);
      this.pipAndSubWindow.ensurePipConfigured(
        true,
        true,
        s.meetingState.screenShareEnabled,
        hasRemoteShare,
        micMuted,
        false,
        s.meetingState.cameraEnabled
      );
    } else if (directCallConnected && s.callSession !== null) {
      const micMuted: boolean = !s.callMicOn;
      const isVideoCall: boolean = s.callSession.callType === CallType.VIDEO || s.callCamOn;
      if (this.lastMicTaskMuted !== micMuted) {
        this.lastMicTaskMuted = micMuted;
        this.continuousTask.setMicrophoneMuted(micMuted).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'task.callSetMicMuted', err);
        });
      }
      if (this.lastShareTaskActive) {
        this.lastShareTaskActive = false;
        this.continuousTask.setScreenShareTaskActive(false).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'task.callClearShare', err);
        });
      }
      this.continuousTask.updateMetadata(
        s.callSession.peerNickname.length > 0 ? s.callSession.peerNickname : s.callSession.peerUserId,
        isVideoCall ? 'Video Call' : 'Audio Call',
        s.callMicOn,
        isVideoCall
      ).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'task.callUpdateMetadata', err);
      });
      this.networkBoost.updateMode(isVideoCall);
      if (isVideoCall) {
        const callTarget: PipVideoTarget | null = this.resolveCallPipTarget(s);
        this.pipAndSubWindow.setOverlayState(this.resolveCallPipOverlay(s, callTarget));
        this.pipAndSubWindow.setVideoTarget(callTarget);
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
        this.pipAndSubWindow.setOverlayState(null);
        this.pipAndSubWindow.setVideoTarget(null);
        this.pipAndSubWindow.stopPip();
      }
    } else {
      if (this.lastShareTaskActive) {
        this.lastShareTaskActive = false;
        this.continuousTask.setScreenShareTaskActive(false).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'task.idleClearShare', err);
        });
      }
      this.pipAndSubWindow.setOverlayState(null);
      this.pipAndSubWindow.setVideoTarget(null);
      this.pipAndSubWindow.stopPip();
    }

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
      .catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'shareFloating.syncVisibility', err);
      });
    this.shareFloatingController
      .syncBackgroundNotification(
        s.meetingState.screenShareEnabled,
        this.appInForeground,
        s.shareOptions.captureSystemAudio
      )
      .catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'shareFloating.syncBgNotif', err);
      });
  }

  public async openSubWindowAnnotation(): Promise<void> {
    const revision: number = ++this.annotationRequestRevision;
    const stage: window.WindowStage | null = EntryRuntimeBridge.getWindowStage();
    const opened: boolean = await this.pipAndSubWindow.openSubWindowAnnotation(stage);
    if (!opened && this.annotationRequestRevision === revision && EntryRuntimeBridge.getWindowStage() === stage) {
      this.openSecondaryRoute(AppSecondaryRoute.ANNOTATION);
    }
  }

  // --- AutomationWS Loopback Host ---

  public startAutomationWs(port: number, secret: string, readyFilePath: string = ''): boolean {
    if (!BuildProfile.DEBUG) {
      return false;
    }
    const safeReadyPath: string = AutomationWsHost.sanitizeReadyFilePath(readyFilePath, this.context);
    return this.automationHost.start(port, secret, {
      executeCommand: async (method: string, paramsJson: string): Promise<string> => {
        return this.executeAutomationCommand(method, paramsJson);
      }
    }, safeReadyPath);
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
    res['visualEffectMode'] = s.visualEffectMode;
    res['panelOpacityDelta'] = clampPanelOpacityDelta(s.panelOpacityDelta);
    res['panelOpacityPercent'] = panelOpacityPercentFromDelta(s.panelOpacityDelta);
    res['backgroundIdlePowerSave'] = s.backgroundIdlePowerSave;
    res['customThemeLoaded'] = CohavoraTheme.hasCustomThemeLoaded();
    res['customThemeName'] = CohavoraTheme.getCustomThemeName();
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
      const rawFt: string | null = this.meetingEngine.getFrameTraceSnapshotJson();
      const ftParsed: FrameTraceSnapshotUi | null = FrameTraceSnapshotParser.parse(rawFt);
      const ftObj: Record<string, Object | null> | null =
        ftParsed !== null && ftParsed.hasData ? FrameTraceSnapshotParser.toSanitizedJson(ftParsed) : null;
      const ftSummary: string = ftParsed !== null && ftParsed.hasData
        ? `mode=${frameTraceModeWireName(ftParsed.mode)} gate=${ftParsed.trailerGate} tracks=${ftParsed.tracks.length}`
        : '';
      const report: string = DiagnosticsSupport.buildRedactedReport(
        this.snapshot.settings.serverUrl,
        this.snapshot.meetingState.meetingId,
        this.meetingEngine.getLatestQos(),
        crashRecords,
        ftSummary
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
      out['qos'] = DiagnosticsSupport.buildRedactedQosObject(this.meetingEngine.getLatestQos());
      if (ftObj !== null) {
        out['frameTrace'] = ftObj as Object;
      }
      return JSON.stringify(out);
    }
    if (method === 'SetFrameTraceConfig') {
      const rawMode: Object | undefined = args['mode'];
      let modeVal: number = -1;
      if (rawMode === undefined || rawMode === null) {
        modeVal = 0;
      } else if (typeof rawMode === 'number') {
        if (Number.isInteger(rawMode) && rawMode >= 0 && rawMode <= 2) {
          modeVal = rawMode;
        }
      } else if (typeof rawMode === 'string') {
        const norm: string = rawMode.trim().toLowerCase();
        if (norm === 'off' || norm === '0') {
          modeVal = 0;
        } else if (norm === 'normal' || norm === '1') {
          modeVal = 1;
        } else if (norm === 'diagnostic' || norm === 'diag' || norm === '2') {
          modeVal = 2;
        }
      }
      if (modeVal < 0 || modeVal > 2) {
        throw new Error('mode must be 0..2 or off/normal/diagnostic.');
      }
      const enablePacketTrailer: boolean = args['enablePacketTrailer'] !== undefined
        ? JsonFieldReader.bool(args, 'enablePacketTrailer', modeVal !== 0)
        : (modeVal !== 0);
      const sampleIntervalMs: number = JsonFieldReader.num(args, 'sampleIntervalMs', 0);
      const diagnosticDurationMs: number = JsonFieldReader.num(args, 'diagnosticDurationMs', 0);
      const maxBytesPerSec: number = JsonFieldReader.num(args, 'maxBytesPerSec', 0);
      const sfuTrailerStripVerified: boolean = JsonFieldReader.bool(args, 'sfuTrailerStripVerified', false);
      if (
        !Number.isInteger(sampleIntervalMs) || sampleIntervalMs < 0 || sampleIntervalMs > 0xFFFFFFFF ||
        !Number.isInteger(diagnosticDurationMs) || diagnosticDurationMs < 0 || diagnosticDurationMs > 0xFFFFFFFF ||
        !Number.isInteger(maxBytesPerSec) || maxBytesPerSec < 0 || maxBytesPerSec > 0xFFFFFFFF
      ) {
        throw new Error('FrameTrace intervals and budget must be non-negative 32-bit integers.');
      }
      const rawTargets: Object | undefined = args['targetTrackSids'];
      const targetTrackSids: Array<string> = [];
      if (rawTargets !== undefined && rawTargets !== null) {
        if (!Array.isArray(rawTargets) || rawTargets.length > 2) {
          throw new Error('targetTrackSids must be an array of at most 2 track SIDs.');
        }
        const items: Array<Object> = rawTargets as Array<Object>;
        for (let i: number = 0; i < items.length; i++) {
          if (typeof items[i] !== 'string' || !FrameTraceSnapshotParser.isSafeOpaqueSid(items[i] as string)) {
            throw new Error('targetTrackSids must contain valid opaque track SIDs.');
          }
          targetTrackSids.push(items[i] as string);
        }
      }
      const applyRes: FrameTraceApplyResult = this.meetingEngine.setFrameTraceConfig(
        modeVal,
        enablePacketTrailer,
        sampleIntervalMs,
        diagnosticDurationMs,
        maxBytesPerSec,
        sfuTrailerStripVerified,
        targetTrackSids
      );
      if (applyRes.status !== 0) {
        throw new Error(`setFrameTraceConfig failed (${applyRes.status})`);
      }
      out['ok'] = true;
      out['status'] = applyRes.status;
      out['mode'] = modeVal;
      out['enablePacketTrailer'] = enablePacketTrailer;
      out['applied'] = applyRes.applied;
      return JSON.stringify(out);
    }
    if (method === 'GetFrameTraceSnapshot') {
      const rawFt: string | null = this.meetingEngine.getFrameTraceSnapshotJson();
      if (rawFt === null || rawFt.length === 0) {
        const emptyRes: Record<string, Object | null> = {};
        emptyRes['ok'] = false;
        emptyRes['snapshot'] = null;
        return JSON.stringify(emptyRes);
      }
      const parsedFt: Record<string, Object> | null = JsonFieldReader.parseRecord(rawFt);
      if (parsedFt === null) {
        throw new Error('Malformed FrameTrace snapshot JSON.');
      }
      out['ok'] = true;
      out['snapshot'] = parsedFt;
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
      const next: UserSettings = copyUserSettings(this.pendingSettings ?? this.snapshot.settings);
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
      if (args['theme'] !== undefined) {
        const rawTheme: string = JsonFieldReader.str(args, 'theme').trim().toLowerCase();
        if (rawTheme === 'system' || rawTheme === 'auto' || rawTheme === 'follow_system') {
          next.appearanceMode = AppearanceMode.SYSTEM;
        } else if (rawTheme === 'obsidian') {
          next.appearanceMode = AppearanceMode.OBSIDIAN;
        } else if (rawTheme === 'business_light' || rawTheme === 'businesslight' || rawTheme === 'light') {
          next.appearanceMode = AppearanceMode.BUSINESS_LIGHT;
        } else if (rawTheme === 'teal') {
          next.appearanceMode = AppearanceMode.TEAL;
        }
      }
      if (args['clearCustomTheme'] !== undefined && JsonFieldReader.bool(args, 'clearCustomTheme', false)) {
        await this.settingsStore.clearCustomThemeAsync();
        CohavoraTheme.setCustomThemeMeta(false, '', 0, 0, -1);
        CohavoraTheme.bumpCustomThemeRevision();
        if (next.visualEffectMode === 'custom') {
          next.visualEffectMode = 'off';
        }
      }
      const customZipB64: string = JsonFieldReader.str(args, 'customThemeZipBase64').trim();
      const customShareCode: string = JsonFieldReader.str(args, 'customThemeShareCode').trim();
      if (customZipB64.length > 0) {
        const helper: util.Base64Helper = new util.Base64Helper();
        const bytes: Uint8Array = helper.decodeSync(customZipB64);
        const res: Array<string> | null = await this.settingsStore.applyCustomThemePayloadAsync('zip', bytes);
        if (res === null || res[0] !== '1') {
          const reason: string = res !== null ? `${res[1] ?? ''} ${res[2] ?? ''}`.trim() : 'apply failed';
          throw new Error(`Custom theme zip rejected: ${reason}`);
        }
        const resolvedName: string = res.length > 3 ? res[3] : '';
        const tonePolicy: number = res.length > 4 ? Number(res[4]) || 0 : 0;
        const bgRgb: number = res.length > 5 ? (Number(res[5]) >>> 0) : 0;
        const rawLuma: number = res.length > 6 ? Number(res[6]) : -1;
        const meanLuma: number = Number.isFinite(rawLuma) ? rawLuma : -1;
        CohavoraTheme.setCustomThemeMeta(true, resolvedName, tonePolicy, bgRgb, meanLuma);
        CohavoraTheme.bumpCustomThemeRevision();
        next.visualEffectMode = 'custom';
      } else if (customShareCode.length > 0) {
        const codeBytes: Uint8Array = util.TextEncoder.create('utf-8').encodeInto(customShareCode);
        const res: Array<string> | null = await this.settingsStore.applyCustomThemePayloadAsync('share', codeBytes);
        if (res === null || res[0] !== '1') {
          const reason: string = res !== null ? `${res[1] ?? ''} ${res[2] ?? ''}`.trim() : 'apply failed';
          throw new Error(`Custom theme share code rejected: ${reason}`);
        }
        const resolvedName: string = res.length > 3 ? res[3] : '';
        const tonePolicy: number = res.length > 4 ? Number(res[4]) || 0 : 0;
        const bgRgb: number = res.length > 5 ? (Number(res[5]) >>> 0) : 0;
        const rawLuma: number = res.length > 6 ? Number(res[6]) : -1;
        const meanLuma: number = Number.isFinite(rawLuma) ? rawLuma : -1;
        CohavoraTheme.setCustomThemeMeta(true, resolvedName, tonePolicy, bgRgb, meanLuma);
        CohavoraTheme.bumpCustomThemeRevision();
        next.visualEffectMode = 'custom';
      }
      if (args['visualEffectMode'] !== undefined) {
        const rawFx: string = JsonFieldReader.str(args, 'visualEffectMode').trim().toLowerCase();
        next.visualEffectMode = CohavoraTheme.normalizeVisualEffectMode(
          rawFx === 'simple' ? 'off' : rawFx
        );
      }
      if (args['panelOpacityPercent'] !== undefined) {
        const pct: number = JsonFieldReader.num(args, 'panelOpacityPercent', 72);
        next.panelOpacityDelta = panelOpacityDeltaFromPercent(pct);
      } else if (args['panelOpacityDelta'] !== undefined) {
        const delta: number = JsonFieldReader.num(args, 'panelOpacityDelta', next.panelOpacityDelta);
        next.panelOpacityDelta = clampPanelOpacityDelta(delta);
      }
      if (args['backgroundIdlePowerSave'] !== undefined) {
        next.backgroundIdlePowerSave = JsonFieldReader.bool(
          args,
          'backgroundIdlePowerSave',
          next.backgroundIdlePowerSave
        );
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
      let remoteParticipantCount: number = 0;
      for (let i: number = 0; i < liveMeeting.participants.length; i++) {
        if (!liveMeeting.participants[i].isLocal) {
          remoteParticipantCount += 1;
        }
      }
      const safePageSize: number = Math.max(1, this.viewportPageSize);
      const viewportTotalPages: number = Math.max(1, Math.ceil(remoteParticipantCount / safePageSize));
      out['inMeeting'] = this.snapshot.inMeeting;
      out['hasActiveRoom'] = this.snapshot.inMeeting && liveMeeting.meetingId.length > 0;
      out['pipActive'] = this.snapshot.pipActive;
      out['meetingConnected'] = liveMeeting.connected;
      out['isMeetingReady'] = liveMeeting.connected;
      out['isHost'] = liveMeeting.localRole === ParticipantRole.HOST;
      out['allMutedByHost'] = liveMeeting.allMutedByHost === true;
      out['spotlightParticipantId'] = liveMeeting.spotlightParticipantId;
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
      out['remoteParticipantCount'] = remoteParticipantCount;
      out['viewportPage'] = this.viewportPageIndex;
      out['viewportPageSize'] = safePageSize;
      out['viewportTotalPages'] = viewportTotalPages;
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
      } catch (capErr) {
        CohavoraLogger.warn(LOG_TAG, 'wsGetState.capabilities', capErr as Object);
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
      const defaultAllowHttp: boolean = this.snapshot.settings.allowHttpCleartext ||
        (BuildProfile.DEBUG && srv.trim().toLowerCase().startsWith('http://'));
      const allowHttp: boolean = JsonFieldReader.bool(
        args,
        'allowHttp',
        JsonFieldReader.bool(args, 'allowInsecureHttp', defaultAllowHttp)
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
      const response = await this.bookMeeting(
        JsonFieldReader.str(args, 'title', 'Cohavora Scheduled Meeting'),
        startMs,
        JsonFieldReader.num(args, 'durationMin', JsonFieldReader.num(args, 'durationMinutes', 30)),
        JsonFieldReader.str(args, 'password'),
        JsonFieldReader.bool(args, 'e2eeEnabled', JsonFieldReader.bool(args, 'e2eeRequired', false))
      );
      const detail = response === null ? null :
        JsonFieldReader.obj(response, 'detail');
      const booked: ScheduledMeetingItem | null = detail === null ? null :
        OpenMeetingJsonParsers.parseScheduledMeeting(detail);
      const id: string = booked?.meetingId ?? '';
      out['ok'] = id.length > 0;
      out['upcomingCount'] = this.snapshot.catalog.upcomingMeetings.length;
      out['latestUpcomingId'] = id;
      out['meetingId'] = id;
      out['meetingCode'] = booked?.meetingNumber ?? '';
      out['title'] = booked?.title ?? '';
      return JSON.stringify(out);
    }
    if (method === 'cancel_meeting') {
      out['ok'] = await this.cancelScheduledMeeting(JsonFieldReader.str(args, 'meetingId'));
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
      await this.contactsCoord.refreshContactsAndOrg(this.authRevision);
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
      const nextSettings: UserSettings = copyUserSettings(this.pendingSettings ?? this.snapshot.settings);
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
    if (method === 'RecallChatMessage') {
      const mid: string = JsonFieldReader.str(args, 'messageId').trim();
      if (mid.length === 0) {
        throw new Error('messageId is required.');
      }
      this.meetingEngine.recallChatMessage(mid);
      out['ok'] = true;
      return JSON.stringify(out);
    }
    if (method === 'ModerateMeeting') {
      const act: string = JsonFieldReader.str(args, 'action').trim().toLowerCase();
      const target: string = JsonFieldReader.str(args, 'targetIdentity').trim();
      if (act === 'mute_all') {
        this.meetingEngine.sendModerationCommand(ModerationCommandType.MUTE_ALL, '', true);
      } else if (act === 'unmute_all') {
        this.meetingEngine.sendModerationCommand(ModerationCommandType.UNMUTE_ALL, '', false);
      } else if (act === 'mute_participant') {
        this.meetingEngine.sendModerationCommand(ModerationCommandType.MUTE_PARTICIPANT, target, true);
      } else if (act === 'spotlight') {
        this.meetingEngine.sendModerationCommand(ModerationCommandType.SPOTLIGHT, target, target.length > 0);
      } else if (act === 'remove_participant') {
        await this.removeMeetingParticipant(target);
      } else {
        throw new Error(`Unsupported moderation action: ${act}`);
      }
      out['ok'] = true;
      out['action'] = act;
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
        row['recipientIdentity'] = m.recipientIdentity !== undefined ? m.recipientIdentity : '';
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
        const outcome = await this.meetingEngine.setMicrophoneEnabled(desired);
        out['ok'] = outcome.allowed && outcome.effectiveValue === desired;
      } else {
        const outcome = await this.meetingEngine.toggleMicrophone(true);
        out['ok'] = outcome.allowed;
      }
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
      this.viewportPageSize = Math.max(1, Math.min(9, JsonFieldReader.num(args, 'pageSize', this.viewportPageSize)));
      this.viewportPageIndex = 0;
      const handledByUi: boolean = this.meetingEngine.requestViewportSync(
        this.viewportPageIndex,
        this.viewportPageSize,
        this.viewportLayoutModeName
      );
      if (!handledByUi) {
        this.meetingEngine.updateViewportPlan(
          this.viewportPageSize,
          1280,
          720,
          this.meetingEngine.getState().pinnedParticipantId,
          [],
          modeInt,
          this.viewportPageIndex,
          { pageSize: this.viewportPageSize }
        );
        this.patchSnapshot({
          viewportPageSyncPage: this.viewportPageIndex,
          viewportPageSyncPageSize: this.viewportPageSize,
          viewportPageSyncLayoutMode: this.viewportLayoutModeName,
          viewportPageSyncNonce: this.snapshot.viewportPageSyncNonce + 1
        });
      }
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
      const handledByUi: boolean = this.meetingEngine.requestViewportSync(
        this.viewportPageIndex,
        this.viewportPageSize,
        this.viewportLayoutModeName
      );
      if (!handledByUi) {
        this.meetingEngine.updateViewportPlan(
          this.viewportPageSize,
          1280,
          720,
          this.meetingEngine.getState().pinnedParticipantId,
          [],
          modeInt,
          this.viewportPageIndex,
          { pageSize: this.viewportPageSize }
        );
        this.patchSnapshot({
          viewportPageSyncPage: this.viewportPageIndex,
          viewportPageSyncPageSize: this.viewportPageSize,
          viewportPageSyncLayoutMode: this.viewportLayoutModeName,
          viewportPageSyncNonce: this.snapshot.viewportPageSyncNonce + 1
        });
      }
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
        } catch (xmErr) {
          CohavoraLogger.warn(LOG_TAG, 'wsRenderStats.single', xmErr as Object);
        }
      } else {
        try {
          const agg: AggregateXComponentRenderStats = getAggregateBoundXComponentRenderStats();
          renderObj['boundCount'] = agg.boundCount;
          renderObj['renderedFrames'] = agg.renderedFrames;
          renderObj['droppedFrames'] = agg.droppedFrames;
        } catch (aggErr) {
          CohavoraLogger.warn(LOG_TAG, 'wsRenderStats.aggregate', aggErr as Object);
        }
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
      out['qosDetail'] = DiagnosticsSupport.buildRedactedQosObject(qos);
      return JSON.stringify(out);
    }
    if (method === 'RequestAppQuit') {
      this.automationHost.publishEvent(AUTOMATION_SUB_GENERAL, 'AppShuttingDown', '{}');
      out['ok'] = true;
      this.performLogout('').finally(() => {
        try {
          this.context.terminateSelf();
        } catch (qErr) {
          CohavoraLogger.warn(LOG_TAG, 'wsQuit.terminateSelf', qErr as Object);
        }
      });
      return JSON.stringify(out);
    }
    if (method === 'check_update') {
      await this.checkForUpdates();
      out['phase'] = this.snapshot.updateState.phase;
      return JSON.stringify(out);
    }
    if (method === 'GetVideoEffectDiagnostics') {
      this.meetingEngine.ensureMediaEffectsRuntimeBound();
      const fx: MediaEffectsController = this.meetingEngine.getMediaEffectsController();
      const rawDiag: string = fx.getVideoEffectDiagnosticsJson();
      const parsedDiag: Record<string, Object> | null =
        rawDiag.length > 0 ? JsonFieldReader.parseRecord(rawDiag) : null;
      out['ok'] = true;
      out['runtimeBound'] = fx.getState().runtimeBound;
      out['packDir'] = `${this.context.filesDir}/model_packs`;
      const emptyDiag: Record<string, Object> = {};
      out['videoDiagnostics'] = (parsedDiag ?? emptyDiag) as Object;
      return JSON.stringify(out);
    }
    if (method === 'SetVideoEffectConfig') {
      this.meetingEngine.ensureMediaEffectsRuntimeBound();
      const fx: MediaEffectsController = this.meetingEngine.getMediaEffectsController();
      const cfg: VideoEffectConfigUi = createDefaultVideoEffectConfig();
      const rawMode: string = JsonFieldReader.str(args, 'backgroundMode').trim().toLowerCase();
      if (rawMode === 'preset' || rawMode === 'image') {
        cfg.virtualBackground.mode = VirtualBackgroundModeUi.IMAGE;
        const presetId: string = JsonFieldReader.str(args, 'backgroundPresetId').trim();
        const imgPath: string = JsonFieldReader.str(args, 'imagePath').trim();
        if (imgPath.length > 0) {
          cfg.virtualBackground.imagePath = imgPath;
        } else if (presetId.length > 0) {
          cfg.virtualBackground.imagePath = presetId.startsWith('preset://') ? presetId : `preset://${presetId}`;
        }
      } else if (rawMode.length > 0) {
        cfg.virtualBackground.mode = parseVirtualBackgroundModeWire(rawMode);
      }
      if (args['blurStrength'] !== undefined) {
        cfg.virtualBackground.blurStrength = JsonFieldReader.num(args, 'blurStrength', cfg.virtualBackground.blurStrength);
      }
      if (args['edgeFeather'] !== undefined) {
        cfg.virtualBackground.edgeFeather = JsonFieldReader.num(args, 'edgeFeather', cfg.virtualBackground.edgeFeather);
      }
      const skinSmoothing: number = JsonFieldReader.num(args, 'skinSmoothing', 0);
      if (args['skinSmoothing'] !== undefined) {
        cfg.beauty.smooth = skinSmoothing;
        cfg.beauty.enabled = skinSmoothing > 0 || cfg.beauty.enabled;
      }
      if (args['backlightBoost'] !== undefined) {
        const bl: number = JsonFieldReader.num(args, 'backlightBoost', 0);
        cfg.beauty.backlight = bl;
        cfg.beauty.enabled = bl > 0 || cfg.beauty.enabled;
      }
      if (args['lutId'] !== undefined) {
        cfg.beauty.lutId = JsonFieldReader.str(args, 'lutId').trim();
      }
      if (args['lutStrength'] !== undefined) {
        const ls: number = JsonFieldReader.num(args, 'lutStrength', 0);
        cfg.beauty.lutStrength = ls;
        cfg.beauty.enabled = ls > 0 || cfg.beauty.enabled;
      }
      if (args['faceSlimming'] !== undefined) {
        const slim: number = JsonFieldReader.num(args, 'faceSlimming', 0);
        cfg.reshape.slimFace = slim;
        cfg.reshape.enabled = slim > 0 || cfg.reshape.enabled;
      }
      if (args['eyeEnlarge'] !== undefined) {
        const eye: number = JsonFieldReader.num(args, 'eyeEnlarge', 0);
        cfg.reshape.eyeEnlarge = eye;
        cfg.reshape.enabled = eye > 0 || cfg.reshape.enabled;
      }
      if (args['cheekLift'] !== undefined) {
        const jaw: number = JsonFieldReader.num(args, 'cheekLift', 0);
        cfg.reshape.jawSlim = jaw;
        cfg.reshape.enabled = jaw > 0 || cfg.reshape.enabled;
      }
      const ok: boolean = fx.setVideoEffectConfig(cfg);
      const rawDiag: string = fx.getVideoEffectDiagnosticsJson();
      const parsedDiag: Record<string, Object> | null =
        rawDiag.length > 0 ? JsonFieldReader.parseRecord(rawDiag) : null;
      out['ok'] = ok;
      const emptyDiag: Record<string, Object> = {};
      out['videoDiagnostics'] = (parsedDiag ?? emptyDiag) as Object;
      return JSON.stringify(out);
    }
    if (method === 'StartSettingsCameraPreview') {
      this.meetingEngine.ensureMediaEffectsRuntimeBound();
      const front: boolean = JsonFieldReader.bool(args, 'front', true);
      const leaseId: number = await this.meetingEngine.acquireSettingsCameraPreview(front);
      out['ok'] = leaseId > 0;
      out['leaseId'] = leaseId;
      return JSON.stringify(out);
    }
    if (method === 'StopSettingsCameraPreview') {
      const leaseId: number = JsonFieldReader.num(args, 'leaseId', 0);
      if (leaseId > 0) {
        await this.meetingEngine.releaseSettingsCameraPreview(leaseId);
      } else {
        await this.meetingEngine.stopAllSettingsCameraPreviews();
      }
      out['ok'] = true;
      return JSON.stringify(out);
    }
    out['error'] = `Unknown method: ${method}`;
    return JSON.stringify(out);
  }

  // --- AI Copilot Delegation ---

  public async saveProfileSecret(
    scope: AiSettingsProfileScope,
    profileId: string,
    secret: string,
    policy: AiSecretStoragePolicy
  ): Promise<void> {
    await this.copilotCoord.saveProfileSecret(scope, profileId, secret, policy);
  }

  public async clearProfileSecret(scope: AiSettingsProfileScope, profileId: string): Promise<void> {
    await this.copilotCoord.clearProfileSecret(scope, profileId);
  }

  public async changeSecretPolicy(
    scope: AiSettingsProfileScope,
    profileId: string,
    policy: AiSecretStoragePolicy
  ): Promise<void> {
    await this.copilotCoord.changeSecretPolicy(scope, profileId, policy);
  }

  public async selectProfile(scope: AiSettingsProfileScope, id: string): Promise<void> {
    await this.copilotCoord.selectProfile(scope, id);
  }

  public async createProfile(scope: AiSettingsProfileScope): Promise<void> {
    await this.copilotCoord.createProfile(scope);
  }

  public async duplicateProfile(scope: AiSettingsProfileScope, id: string): Promise<void> {
    await this.copilotCoord.duplicateProfile(scope, id);
  }

  public async deleteProfile(scope: AiSettingsProfileScope, id: string): Promise<void> {
    await this.copilotCoord.deleteProfile(scope, id);
  }

  public async probeChatProfile(profile: AiAgentProfile, draftKey?: string): Promise<void> {
    await this.copilotCoord.probeChatProfile(profile, draftKey);
  }

  public async probeSpeechProfile(endpointUrl: string, model: string, draftKey?: string): Promise<void> {
    await this.copilotCoord.probeSpeechProfile(endpointUrl, model, draftKey);
  }

  public clearCurrentAccountAiHistory(): boolean {
    return this.copilotCoord.clearCurrentAccountAiHistory();
  }

  public navigateToAiSettingsFromCopilot(
    caller: 'lobby' | 'meeting',
    subTab: AiSettingsSubTab = 'config',
    highlightItemId?: string
  ): void {
    this.copilotCoord.navigateToAiSettingsFromCopilot(caller, subTab, highlightItemId);
  }

  public returnFromAiSettingsToCaller(): void {
    this.copilotCoord.returnFromAiSettingsToCaller();
  }

  public async pickCopilotImages(): Promise<void> {
    await this.copilotCoord.pickCopilotImages();
  }

  public removePendingCopilotImage(imageId: string): void {
    this.copilotCoord.removePendingCopilotImage(imageId);
  }

  public clearPendingCopilotImages(): void {
    this.copilotCoord.clearPendingCopilotImages();
  }

  public toggleCopilotVoiceInput(target: VoiceInputTarget): void {
    this.copilotCoord.toggleCopilotVoiceInput(target);
  }

  public cancelCopilotVoiceInput(): void {
    this.copilotCoord.cancelCopilotVoiceInput();
  }

  public clearCopilotVoiceInputError(): void {
    this.copilotCoord.clearCopilotVoiceInputError();
  }

  public askCopilot(prompt: string): void {
    this.copilotCoord.askCopilot(prompt);
  }

  public sendCopilotPrompt(prompt: string, contextChips?: Array<CopilotContextChipKind>): void {
    this.copilotCoord.sendCopilotPrompt(prompt, contextChips);
  }

  public sendCopilotFollowup(followup: CopilotFollowupUi): void {
    this.copilotCoord.sendCopilotFollowup(followup);
  }

  public isCopilotEndpointConfigured(): boolean {
    return this.snapshot.copilotEndpointConfigured;
  }

  public getCopilotSlashCommands(prefix: string = '', inMeeting: boolean = this.snapshot.inMeeting): Array<CopilotSlashCommand> {
    return this.copilotCoord.getCopilotSlashCommands(prefix, inMeeting);
  }

  public getCopilotQuickPromptHints(inMeeting: boolean = this.snapshot.inMeeting): Array<string> {
    return this.copilotCoord.getCopilotQuickPromptHints(inMeeting);
  }

  public changeCopilotChatMode(mode: AiChatMode): void {
    this.copilotCoord.changeCopilotChatMode(mode);
  }

  public toggleCopilotE2eeAuth(authorized: boolean): void {
    this.copilotCoord.toggleCopilotE2eeAuth(authorized);
  }

  public createCopilotSession(): void {
    this.copilotCoord.createCopilotSession();
  }

  public switchCopilotSession(sessionId: string): void {
    this.copilotCoord.switchCopilotSession(sessionId);
  }

  public renameCopilotSession(sessionId: string, newTitle: string): void {
    this.copilotCoord.renameCopilotSession(sessionId, newTitle);
  }

  public deleteCopilotSession(sessionId: string): void {
    this.copilotCoord.deleteCopilotSession(sessionId);
  }

  public exportCopilotMarkdown(): void {
    this.copilotCoord.exportCopilotMarkdown();
  }

  public retryCopilotLastTurn(): void {
    this.copilotCoord.retryCopilotLastTurn();
  }

  public regenerateCopilotMessage(messageId: string): void {
    this.copilotCoord.regenerateCopilotMessage(messageId);
  }

  public editAndResendCopilotMessage(
    messageId: string,
    newText: string,
    chips: Array<CopilotContextChipKind>
  ): void {
    this.copilotCoord.editAndResendCopilotMessage(messageId, newText, chips);
  }

  public toggleCopilotChip(chip: CopilotContextChipKind): void {
    this.copilotCoord.toggleCopilotChip(chip);
  }

  public handleCopilotSlashCommand(command: CopilotSlashCommand): void {
    this.copilotCoord.handleCopilotSlashCommand(command);
  }

  public changeCaptionDisplayMode(mode: AiCaptionDisplayMode): void {
    this.copilotCoord.changeCaptionDisplayMode(mode);
  }

  public cancelCopilot(): void {
    this.copilotCoord.cancelCopilot();
  }

  public confirmCopilotAction(actionId: string): void {
    this.copilotCoord.confirmCopilotAction(actionId);
  }

  public rejectCopilotAction(actionId: string): void {
    this.copilotCoord.rejectCopilotAction(actionId);
  }

  public clearCopilot(): void {
    this.copilotCoord.clearCopilot();
  }

  public saveGeneratedMinutes(minutes: StructuredMeetingMinutes): void {
    this.copilotCoord.saveGeneratedMinutes(minutes);
  }

  public deleteSavedMinutes(id: string): void {
    this.copilotCoord.deleteSavedMinutes(id);
  }

  public exportSavedMinutesMarkdown(item: SavedMeetingMinutesItem): void {
    this.copilotCoord.exportSavedMinutesMarkdown(item);
  }

  public cancelAiMeetingMinutes(): void {
    this.copilotCoord.cancelAiMeetingMinutes();
  }

  // --- Coordinator Host Implementations ---

  public getSession(): AuthSession | null {
    return this.snapshot.session;
  }

  public getSessionNickname(): string {
    return this.snapshot.session?.nickname ?? '';
  }

  public onContactNamesChanged(): void {
    this.meetingEngine.refreshResolvedParticipantNames();
  }

  public getSessionUserId(): string {
    return this.snapshot.session !== null ? this.snapshot.session.userId : '';
  }

  public getSessionToken(): string {
    return this.snapshot.session !== null ? this.snapshot.session.imToken : '';
  }

  public getAuthRevision(): number {
    return this.authRevision;
  }

  public getDirectory(): ContactDirectorySnapshot {
    return this.snapshot.directory;
  }

  public getPresence(): ContactPresenceSnapshot {
    return this.snapshot.presence;
  }

  public getContactSearchQuery(): string {
    return this.snapshot.contactSearchQuery;
  }

  public getActiveAccountScope(): AccountScope | null {
    return this.resolveActiveAccountScope();
  }

  public getCachedContactsScope(serverBaseUrl: string, userId: string): AccountScope {
    return AccountScope.create(serverBaseUrl, userId);
  }

  public patchContactsState(patch: ContactsDirectoryPatch): void {
    this.patchSnapshot({
      directory: patch.directory,
      presence: patch.presence,
      contactSearchQuery: patch.contactSearchQuery,
      contactsBusy: patch.contactsBusy
    });
  }

  public getAppInForeground(): boolean {
    return this.appInForeground;
  }

  public getIncomingBanner(): IncomingCallBannerState | null {
    return this.snapshot.incomingBanner;
  }

  public getCallSession(): CallSession | null {
    return this.snapshot.callSession;
  }

  public getCallRoomHandle(): number {
    return this.snapshot.callRoomHandle;
  }

  public getCallMicOn(): boolean {
    return this.snapshot.callMicOn;
  }

  public getCallSpeakerOn(): boolean {
    return this.snapshot.callSpeakerOn;
  }

  public getCallCamOn(): boolean {
    return this.snapshot.callCamOn;
  }

  public getMeetingId(): string {
    return this.snapshot.meetingState.meetingId;
  }

  public patchCallState(patch: CallStatePatch): void {
    this.patchSnapshot({
      inMeeting: patch.inMeeting,
      pipActive: patch.pipActive,
      landscapeShareRequested: patch.landscapeShareRequested,
      incomingBanner: patch.incomingBanner,
      callSession: patch.callSession,
      callRoomHandle: patch.callRoomHandle,
      callMicOn: patch.callMicOn,
      callSpeakerOn: patch.callSpeakerOn,
      callCamOn: patch.callCamOn,
      statusBannerText: patch.statusBannerText,
      activeTab: patch.activeTab
    });
  }

  public getCopilotPendingImages(): Array<CopilotImageAttachment> {
    return this.snapshot.copilotPendingImages;
  }

  public getMinutesGenerating(): boolean {
    return this.snapshot.minutesGenerating;
  }

  public getShareOptions(): ShareProtectionOptions {
    return this.snapshot.shareOptions;
  }

  public patchCopilotState(patch: CopilotStatePatch): void {
    this.patchSnapshot({
      copilotMessages: patch.copilotMessages,
      copilotBusy: patch.copilotBusy,
      copilotConversationState: patch.copilotConversationState,
      copilotEndpointConfigured: patch.copilotEndpointConfigured,
      copilotProfileSummary: patch.copilotProfileSummary,
      copilotPendingImages: patch.copilotPendingImages,
      voiceInputState: patch.voiceInputState,
      hasChatSecret: patch.hasChatSecret,
      hasSpeechSecret: patch.hasSpeechSecret,
      savedChatKeyMismatch: patch.savedChatKeyMismatch,
      chatProbeResult: patch.chatProbeResult,
      speechProbeResult: patch.speechProbeResult,
      minutesGenerating: patch.minutesGenerating,
      minutesErrorText: patch.minutesErrorText,
      minutesSourceLabel: patch.minutesSourceLabel,
      savedMinutesList: patch.savedMinutesList,
      statusBannerText: patch.statusBannerText,
      activeTab: patch.activeTab,
      activeRoute: patch.resetRouteToNone === true ? AppSecondaryRoute.NONE : undefined,
      settingsNavRequest: patch.settingsNavRequest,
      settingsInSubPage: patch.settingsInSubPage,
      settingsResetToRootNonce: patch.incrementSettingsResetNonce === true
        ? this.snapshot.settingsResetToRootNonce + 1
        : undefined,
      reopenLobbyCopilotNonce: patch.incrementReopenLobbyNonce === true
        ? this.snapshot.reopenLobbyCopilotNonce + 1
        : undefined,
      reopenMeetingCopilotNonce: patch.incrementReopenMeetingNonce === true
        ? this.snapshot.reopenMeetingCopilotNonce + 1
        : undefined
    });
  }

  public async updateSettings(next: UserSettings): Promise<void> {
    await this.handleUpdateSettings(next);
  }

  public openWhiteboardRoute(): void {
    this.openSecondaryRoute(AppSecondaryRoute.WHITEBOARD);
  }

  public async refreshCatalogForCopilot(): Promise<void> {
    await this.refreshProfileAndCatalog(this.authRevision);
  }

  public getDirectoryFriends(): Array<ContactUser> {
    return this.contactsCoord.getContacts();
  }

  public getDirectoryGroups(): Array<GroupInfo> {
    return this.contactsCoord.getGroups();
  }

  public resolveDirectoryDisplayName(userId: string): string {
    return this.contactsCoord.resolveDirectoryDisplayName(userId);
  }

  public async sendFriendRequest(targetAccountOrId: string, remark: string): Promise<void> {
    if (!await this.contactsCoord.sendFriendRequest(targetAccountOrId, remark)) {
      throw new Error('A different contact request is already pending');
    }
  }

  public async respondFriendRequest(requestId: string, accept: boolean): Promise<void> {
    await this.contactsCoord.respondFriendRequest(requestId, accept);
  }

  public async toggleStarredContact(userId: string, starred: boolean): Promise<void> {
    await this.contactsCoord.toggleStarredContact(userId, starred);
  }

  public async updateContactBlocked(userId: string, blocked: boolean): Promise<void> {
    await this.contactsCoord.updateContactBlocked(userId, blocked);
  }

  public async updateContactRemark(userId: string, remark: string): Promise<void> {
    await this.contactsCoord.updateContactRemark(userId, remark);
  }

  public async updateContactGroups(userId: string, groupIds: Array<string>): Promise<void> {
    await this.contactsCoord.updateContactGroups(userId, groupIds);
  }

  public async removeContactRelation(userId: string): Promise<void> {
    await this.contactsCoord.removeContactRelation(userId);
  }

  public async manageContactGroup(action: string, groupId: string, name: string, sortOrder: number): Promise<void> {
    await this.contactsCoord.manageContactGroup(action, groupId, name, sortOrder);
  }

  public async searchRemoteDirectory(query: string): Promise<Array<ContactUser>> {
    return this.contactsCoord.searchRemoteDirectory(query);
  }

  public getDirectoryFriendRequests(): Array<FriendRequestItem> {
    return this.contactsCoord.getContactRequests();
  }

  public async startDirectCall(targetUserId: string, targetName: string, callType: CallType): Promise<boolean> {
    if (
      callType !== CallType.UNKNOWN &&
      this.snapshot.session !== null &&
      this.snapshot.session.imToken.length > 0 &&
      targetUserId.trim().length > 0 &&
      !this.isInMeeting() &&
      !this.callCoord.hasActiveOrSessionCall() &&
      this.snapshot.incomingBanner === null
    ) {
      await this.leaveActiveChannelVoiceIfNeeded();
    }
    return this.callCoord.startDirectCall(targetUserId, targetName, callType);
  }

  public getAssistantExecutor(): AssistantHostExecutor {
    return this;
  }

  public buildQuickPromptHints(useZh: boolean, inMeeting: boolean): Array<string> {
    return this.buildCopilotQuickPromptHints(useZh, inMeeting);
  }

  public buildDefaultProfileName(useZh: boolean, scope: AiSettingsProfileScope, index: number): string {
    return this.buildDefaultAiProfileName(useZh, scope, index);
  }

  // --- AssistantHostExecutor ---

  public isInMeeting(): boolean {
    return this.snapshot.inMeeting;
  }

  public isE2eeEnabled(): boolean {
    return this.snapshot.inMeeting && this.snapshot.meetingState.e2eeEnabled;
  }

  public getRestrictedDeptIds(): Array<string> {
    return this.contactsCoord.getRestrictedDeptIds();
  }

  public getUiGroundingLabelsJson(): string {
    return buildHarmonyUiGroundingLabelsJson();
  }

  public getSharePrivacyShieldEnabled(): boolean {
    return this.snapshot.shareOptions.privacyMode;
  }

  public getShareHighClarityEnabled(): boolean {
    return this.snapshot.shareOptions.highClarity;
  }

  public isE2eeContextAuthorized(): boolean {
    return this.copilotCoord.isE2eeContextAuthorized();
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
    return (
      this.snapshot.settings.copilotAllowAccountTools &&
      this.snapshot.session !== null &&
      !isGuestAuthSession(this.snapshot.session)
    );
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
    return this.contactsCoord.getContacts();
  }

  public isStarredContact(userId: string): boolean {
    return this.contactsCoord.isStarredContact(userId);
  }

  public getGroups(): Array<GroupInfo> {
    return this.contactsCoord.getGroups();
  }

  public getDepartments(): Array<OrgDepartment> {
    return this.contactsCoord.getDepartments();
  }

  public getDeptMembers(deptId: string): Array<OrgMember> {
    return this.contactsCoord.getDeptMembers(deptId);
  }

  public getContactRequests(): Array<FriendRequestItem> {
    return this.contactsCoord.getContactRequests();
  }

  public getAppUpdateUiState(): AppUpdateUiState {
    return this.snapshot.updateState;
  }

  public getMediaDeviceSummary(): AssistantMediaDeviceSummary {
    return this.copilotCoord.getMediaDeviceSummary();
  }

  public async checkForUpdatesNow(): Promise<AppUpdateUiState> {
    await this.checkForUpdates();
    return this.snapshot.updateState;
  }

  public async executePreparedAction(toolId: string, argsJson: string): Promise<string> {
    return this.copilotCoord.executeAssistantWriteTool(
      toolId,
      argsJson,
      (
        micOn: boolean,
        camOn: boolean,
        e2eeRequired: boolean,
        key: string,
        customTitle: string,
        durationMin: number
      ): Promise<boolean> =>
        this.createImmediateMeetingWithOptions(micOn, camOn, e2eeRequired, key, customTitle, durationMin),
      (
        code: string,
        password: string,
        micOn: boolean,
        camOn: boolean,
        e2eeEnabled: boolean,
        e2eeKey: string
      ): Promise<boolean> =>
        this.joinMeeting(code, password, micOn, camOn, e2eeEnabled, e2eeKey),
      async (meetingId: string): Promise<void> => { await this.cancelScheduledMeeting(meetingId); }
    );
  }
}
