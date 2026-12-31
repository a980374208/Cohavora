// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export {
  ActiveSessionInfo,
  RefreshTokenResult,
  UserProfile,
  AuthSession,
  CaptchaChallenge,
  PasswordPolicy,
  RegisterAccountRequest,
  AccountInfoUpdateRequest,
  createEmptyUserProfile,
  isGuestAuthSession,
  isLocalOnlyGuestAuthSession
} from './src/main/ets/AuthModels';

export {
  CallType,
  CallPhase,
  CallInviteMessage,
  CallSession,
  IncomingCallBannerState,
  createIdleCallSession,
  parseCallTypeWire
} from './src/main/ets/CallModels';

export {
  ContactUser,
  FriendRequestStatus,
  FriendRequestItem,
  GroupInfo,
  ContactDirectorySnapshot,
  contactDisplayName
} from './src/main/ets/ContactModels';

export {
  UserPresenceStatus,
  ContactPresenceEntry,
  ContactPresenceSnapshot
} from './src/main/ets/ContactPresenceSnapshot';

export {
  OrgDepartment,
  OrgMember,
  OrgTreeModel,
  VisibleOrgNodeKind,
  VisibleOrgNode,
  createEmptyOrgTree
} from './src/main/ets/OrgTreeModel';

export {
  MeetingRecordStatus,
  ScheduledMeetingItem,
  MeetingRecordItem,
  MeetingScheduleCatalog,
  createEmptyMeetingCatalog,
  resolveScheduledMeetingE2eeConfirmed,
  isScheduledMeetingE2eeEnabled
} from './src/main/ets/MeetingScheduleCatalog';

export {
  ParticipantRole,
  TileQuality,
  ParticipantUiState,
  ChatAttachmentMetadata,
  ChatMessage,
  TranscriptSegment,
  CaptionSettings,
  RecordingPhase,
  RecordingStatus,
  MeetingSessionSummary,
  MeetingUiState,
  createInitialMeetingUiState,
  cloneChatMessages,
  countNewRemoteMessages,
  cloneMeetingUiState,
  VoiceInputPhase,
  VoiceInputTarget,
  VoiceInputUiState,
  createIdleVoiceInputState,
  appendVoiceInputText
} from './src/main/ets/MeetingState';
export {
  ParticipantTileVm,
  MeetingRoomStoreV2,
  buildRepeatVirtualScrollOptions
} from './src/main/ets/MeetingViewModelV2';

export {
  WorkspaceMode,
  workspaceModeToNativeCode,
  workspaceModeFromNativeCode,
  VideoQualityPreset,
  VideoEncoderMode,
  VideoCodecPreference,
  UserSettings,
  BASE_PANEL_OPACITY_PERCENT,
  MIN_PANEL_OPACITY_PERCENT,
  MAX_PANEL_OPACITY_PERCENT,
  MIN_PANEL_OPACITY_DELTA,
  MAX_PANEL_OPACITY_DELTA,
  clampPanelOpacityDelta,
  panelOpacityPercentFromDelta,
  panelOpacityDeltaFromPercent,
  normalizeVideoCodecPreference,
  resolvePublishVideoCodec,
  createDefaultUserSettings,
  copyUserSettings,
  DEFAULT_TRANSLATION_TARGET_LANGUAGE,
  DEFAULT_VAD_THRESHOLD_DB,
  DEFAULT_VAD_SILENCE_COMMIT_MS,
  effectiveAiProfiles,
  activeAiProfile,
  effectiveAiSpeechProfiles,
  activeAiSpeechProfile,
  resolveSpeechProfileForRuntime,
  resolveTranslationProfile
} from './src/main/ets/SettingsModels';

export {
  WhiteboardTool,
  WhiteboardPoint,
  WhiteboardStroke,
  WhiteboardPage,
  WhiteboardScene,
  WhiteboardPermission,
  RemoteWhiteboardUiState,
  createEmptyWhiteboardScene
} from './src/main/ets/WhiteboardModels';

export {
  QosTier,
  QosMetricsSnapshot,
  PipelineLatencySample,
  PipelineStageMetric,
  createEmptyQosSnapshot,
  FrameTraceModeUi,
  frameTraceModeWireName,
  parseFrameTraceModeName,
  frameTraceModeFromWire,
  FrameTraceApplyResult,
  FrameTraceCountersUi,
  createEmptyFrameTraceCounters,
  FrameTracePeerUi,
  FrameTracePresentationCountsUi,
  createEmptyFrameTracePresentationCounts,
  FrameTraceStageUi,
  FrameTraceLatestFrameUi,
  FrameTraceTrackUi,
  FrameTraceSnapshotUi
} from './src/main/ets/QosModels';

export {
  RemoteControlRole,
  RemoteControlPhase,
  RemoteControlSessionState,
  ControlInputType,
  ControlInputEvent,
  AnnotationTool,
  AnnotationDrawAction,
  AnnotationPoint,
  AnnotationStroke,
  AnnotationSessionState,
  createIdleRemoteControlState
} from './src/main/ets/RemoteControlModels';

export {
  SessionLifecyclePhase,
  SessionLifecycleEventType,
  SessionLifecyclePolicy,
  SessionLifecycleSnapshot,
  createDefaultSessionPolicy
} from './src/main/ets/SessionLifecycleContract';

export {
  MediaIntentAction,
  MediaIntentOutcome
} from './src/main/ets/MediaIntentContract';

export {
  AppearanceMode,
  appearanceModeFromStorage
} from './src/main/ets/AppearanceMode';

export {
  AppLanguage,
  AppLanguageOption,
  SUPPORTED_APP_LANGUAGES,
  AppLocale
} from './src/main/ets/AppLanguage';

export {
  APP_LANGUAGE_STORAGE_KEY,
  RawLocaleLoader,
  AppStrings
} from './src/main/ets/AppStrings';

export { OpenMeetingErrorFormatter } from './src/main/ets/OpenMeetingErrorFormatter';

export {
  MeetingDisconnectReason,
  MeetingDisconnectNotice
} from './src/main/ets/MeetingDisconnectNotice';

export {
  MeetingWindowOrientationMode,
  MeetingOrientationPolicy
} from './src/main/ets/MeetingOrientationPolicy';

export {
  PipRationalAspect,
  PipPolicy
} from './src/main/ets/PipPolicy';

export {
  FloatingPosition,
  FloatingWindowPhysics
} from './src/main/ets/FloatingWindowPhysics';

export {
  ShareFitRect,
  ViewportTransformState,
  ShareViewportMath
} from './src/main/ets/ShareViewportMath';

export {
  AppUpdateInfo,
  AppUpdateCheckPhase,
  AppUpdateUiState,
  createIdleAppUpdateUiState
} from './src/main/ets/AppUpdateUi';

export { CohavoraLazyDataSource } from './src/main/ets/mvd/CohavoraLazyDataSource';
export {
  GroupedContactRowKind,
  GroupedContactRow,
  groupedContactRowKey,
  groupedContactRowSameContent,
  ContactGroupedLazyModel
} from './src/main/ets/mvd/ContactGroupedLazyModel';
export {
  MeetingSpeechMode,
  AiProtocolDialect,
  AiReasoningEffort,
  AiChatMode,
  AiSecretStoragePolicy,
  AiSpeechSourceMode,
  AiVoiceInputMode,
  AiCaptionDisplayMode,
  AiTranslationWorkingMode,
  MeetingMinutesSource,
  AiCapabilitySupport,
  AiModelCapabilities,
  AiKeyEndpointMismatchSeverity,
  AiKeyEndpointMismatchKind,
  AiKeyEndpointMismatch,
  CopilotContextChipKind,
  CopilotSlashCommand,
  DEFAULT_AI_AGENT_PROFILE_ID,
  DEFAULT_AI_SPEECH_PROFILE_ID,
  MAX_AI_PROFILES,
  MAX_COPILOT_IMAGES_PER_MESSAGE,
  CopilotImageAttachment,
  isValidCopilotImageAttachment,
  copilotImageToDataUrl,
  CopilotActionItemUi,
  copilotContextChipHashTag,
  AiAgentProfile,
  AiSpeechProfile,
  copyStringMap,
  createDefaultAiAgentProfile,
  cloneAiAgentProfile,
  createDefaultAiSpeechProfile,
  cloneAiSpeechProfile,
  aiProtocolDialectFromWire,
  aiReasoningEffortFromWire,
  aiChatModeFromWire,
  aiSecretPolicyFromWire,
  aiSpeechSourceModeFromWire,
  aiVoiceInputModeFromWire,
  aiCaptionDisplayModeFromWire,
  aiTranslationWorkingModeFromWire,
  CopilotRole,
  CopilotPendingActionStatus,
  CopilotToolStepStatus,
  CopilotToolStepUi,
  CopilotFollowupSubmitMode,
  CopilotFollowupEffect,
  CopilotFollowupUi,
  CopilotPendingActionUi,
  CopilotMessageUi,
  CopilotSessionSummaryUi,
  CopilotProbeResultUi,
  CopilotConversationUiState,
  createIdleCopilotConversationState,
  SavedMeetingMinutesItem
} from './src/main/ets/CopilotModels';
export {
  OrgTreeLazyModel,
  orgNodeKey,
  orgNodeSameContent
} from './src/main/ets/mvd/OrgTreeLazyModel';

export {
  GUILD_PERM_VIEW,
  GUILD_PERM_SEND_MSG,
  GUILD_PERM_MANAGE_MSG,
  GUILD_PERM_MANAGE_TEXT_CH,
  GUILD_PERM_CONNECT_VOICE,
  GUILD_PERM_SPEAK_VOICE,
  GUILD_PERM_SHARE_SCREEN,
  GUILD_PERM_KICK_VOICE,
  GUILD_PERM_MANAGE_VOICE_CH,
  GUILD_PERM_CREATE_INVITE,
  GUILD_PERM_MANAGE_ROLES,
  GUILD_PERM_ADMIN,
  DND_DURATION_OFF_MINUTES,
  DND_DURATION_15_MINUTES,
  DND_DURATION_1_HOUR_MINUTES,
  DND_DURATION_8_HOURS_MINUTES,
  DND_DURATION_24_HOURS_MINUTES,
  DND_DURATION_UNTIL_TURNED_OFF,
  hasGuildPermission,
  GuildRole,
  GuildChannel,
  VoiceMemberState,
  GuildSnapshot,
  GuildBan,
  UploadedMediaInfo,
  UpsertGuildRoleResult,
  DeleteGuildRoleResult,
  UpdateGuildPatch,
  UpsertGuildRoleInput,
  GuildMember,
  MessageReaction,
  ChannelMessage,
  ChannelMessagePage,
  JoinVoiceCredentials,
  CreateGuildInviteResult,
  SetGuildPrefPatch,
  SetGuildPrefResult,
  DmThread,
  DmMessage,
  DmMessagePage,
  DmSendResult,
  GuildTemplateChannelPreview,
  GuildManagementRoleSpec,
  GuildTemplateItem,
  GuildTemplatesCatalog,
  VoiceStateUpdatedWsEvent,
  ChannelMessageDeletedWsEvent,
  GuildStructureUpdatedWsEvent,
  GuildMemberRoleUpdatedWsEvent,
  ParticipantLocalAudioPref,
  ParticipantAudioPrefsStore,
  copyStringList,
  copyGuildRole,
  copyGuildChannel,
  copyVoiceMemberState,
  copyGuildSnapshot,
  copyGuildMember,
  copyMessageReaction,
  copyChannelMessage,
  copyDmThread,
  copyDmMessage,
  setActiveMediaServerBaseUrl,
  getActiveMediaServerBaseUrl,
  resolveChannelMediaUrl
} from './src/main/ets/GuildChannelModels';
