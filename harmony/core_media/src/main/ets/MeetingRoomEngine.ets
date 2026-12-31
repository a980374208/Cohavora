// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { display } from '@kit.ArkUI';
import { JSON, util } from '@kit.ArkTS';
import {
  BusinessNativeBridge,
  CohavoraLogger,
  KERNEL_FRAME_META_FRAME_ID,
  KernelConnectionState,
  KernelLocalVideoTarget,
  KernelNativeBridge,
  KernelTrackKind,
  KernelTrackSource,
  KernelVideoFormat,
  KernelVideoLayoutMode,
  NativeAudioSourceConfig,
  NativeChatParsedPacket,
  NativeConnectOptions,
  NativeE2eeRatchetResult,
  NativeE2eeStatus,
  NativeFrameTraceConfig,
  NativeMicCaptureConfig,
  NativeParticipantIdentityKey,
  NativePlatform3aDirective,
  NativePublishAudioOptions,
  KernelSenderOrigin,
  NativeRoomCallbacks,
  NativeViewportMediaPlan,
  NativeWhiteboardProjection,
  NativeWhiteboardStrokeInput
} from 'core_kernel';
import {
  AiAgentProfile,
  AiSpeechProfile,
  AiSpeechSourceMode,
  AiTranslationWorkingMode,
  AppLanguage,
  AppStrings,
  ChatAttachmentMetadata,
  ChatMessage,
  DEFAULT_AI_AGENT_PROFILE_ID,
  DEFAULT_AI_SPEECH_PROFILE_ID,
  FrameTraceApplyResult,
  FrameTraceModeUi,
  FrameTraceSnapshotUi,
  MediaIntentAction,
  MediaIntentOutcome,
  MeetingDisconnectNotice,
  MeetingDisconnectReason,
  MeetingSpeechMode,
  MeetingUiState,
  ParticipantRole,
  ParticipantUiState,
  QosMetricsSnapshot,
  RecordingPhase,
  RemoteControlSessionState,
  TileQuality,
  TranscriptSegment,
  UserSettings,
  VideoCodecPreference,
  VideoEncoderMode,
  VideoQualityPreset,
  WhiteboardPage,
  WhiteboardScene,
  WhiteboardStroke,
  cloneChatMessages,
  cloneMeetingUiState,
  createDefaultAiAgentProfile,
  createDefaultAiSpeechProfile,
  createDefaultUserSettings,
  createEmptyQosSnapshot,
  createEmptyWhiteboardScene,
  createIdleRemoteControlState,
  createInitialMeetingUiState,
  frameTraceModeFromWire,
  frameTraceModeWireName,
  resolvePublishVideoCodec
} from 'core_model';
import { JsonFieldReader, OpenMeetingJsonParsers, SafeLogRedactor } from 'core_network';
import { AiSecretStore } from 'core_storage';
import { AiModelCapabilitiesResolver } from './AiModelCapabilities';
import {
  AnnotationSyncBus,
  TOPIC_ANNOTATION_V2
} from './AnnotationSyncBus';
import {
  ChatTransferSession,
  TOPIC_CHAT_DATA
} from './ChatAttachmentCoordinatorBridge';
import { CrashEvidenceRecord, CrashEvidenceStore } from './CrashEvidenceStore';
import { DanmakuPollController } from './DanmakuPollController';
import { DiagnosticsSupport } from './DiagnosticsSupport';
import { FrameTraceSnapshotParser } from './FrameTraceSnapshotParser';
import { LiveTranscriptAggregator, TranscriptListener } from './LiveTranscriptAggregator';
import { LocalMeetingRecorder } from './LocalMeetingRecorder';
import { BUILTIN_VISION_EFFECT_PACK_ID, MediaEffectsController } from './MediaEffectsController';
import {
  DecodedNotifyMeetingEvent,
  MOD_ACTION_END_MEETING_FOR_ALL,
  MOD_ACTION_LOWER_HAND,
  MOD_ACTION_MUTE_ALL,
  MOD_ACTION_MUTE_PARTICIPANT,
  MOD_ACTION_REMOVE_PARTICIPANT,
  MOD_ACTION_SPOTLIGHT,
  MOD_ACTION_STREAM_OPERATE,
  MOD_ACTION_UNMUTE_ALL,
  MeetingModerationCodec,
  ModerationCommandType,
  ModerationPacket,
  RoomAuthorityInfo,
  StreamOperateEvent,
  TOPIC_CONTROL,
  TOPIC_MODERATION
} from './MeetingModerationCodec';
import { MeetingRetirement, MeetingSessionTasks } from './MeetingSessionTasks';
import { MeetingMediaRecovery, RecoveryMedia } from './MeetingMediaRecovery';
import { CHAT_HISTORY_LIMIT, MeetingAttachmentTransfers } from './MeetingAttachmentTransfers';
import { MeetingParticipantRoster } from './MeetingParticipantRoster';
import {
  MEDIA_ACTION_RESUME_MIC,
  MEDIA_INTERRUPT_AUDIO_FOCUS_PERMANENT,
  MEDIA_INTERRUPT_AUDIO_FOCUS_TRANSIENT,
  MediaPrepState,
  NativeMediaIntentDriver,
  RECONNECT_POLICY_PRESERVE_INTENT
} from './NativeMediaIntentDriver';
import {
  NativeRemoteControlSession,
  RemoteControlPeerStamp,
  TOPIC_REMOTE_CONTROL_V2
} from './NativeRemoteControlSession';
import {
  LIFECYCLE_TRACK_AUDIO,
  LIFECYCLE_TRACK_VIDEO,
  NativeSessionLifecycleDriver,
  SessionLifecycleTransitionSummary,
  STARTUP_MODE_PER_TRACK_INDEPENDENT,
  TRACK_REQ_NOT_REQUESTED,
  TRACK_REQ_OPTIONAL,
  TRACK_STARTUP_FAILED,
  TRACK_STARTUP_READY
} from './NativeSessionLifecycleDriver';
import { OhosAudioFocusController } from './OhosAudioFocusController';
import { OhosAudioRouteController } from './OhosAudioRouteController';
import {
  CameraCaptureDimensions,
  OhosCameraCapturer,
  dimensionsForPreset
} from './OhosCameraCapturer';
import {
  OhosScreenShareManager,
  ScreenShareFailureReason,
  ScreenShareOptions,
  createDefaultScreenShareOptions
} from './OhosScreenShareManager';
import { QosStatsTracker } from './QosStatsTracker';
import { SpeechEngine, SpeechTranscriptEvent } from './SpeechEngine';
import {
  OfflineAsrCaptionEvent,
  OhosOfflineMeetingSpeech
} from './OhosOfflineMeetingSpeech';
import {
  MeetingCaptionTranslator,
  RoomAgentTranslationConfig,
  RoomAgentTranslationJob,
  RoomAgentTranslationQueue,
  RoomCaptionAgentController
} from './RoomCaptionAgentController';
import { SystemNetworkMonitor } from './SystemNetworkMonitor';
import { WhiteboardSnapshotParser } from './WhiteboardSnapshotParser';

const TOPIC_CHAT: string = TOPIC_CHAT_DATA;
const LOG_TAG: string = 'MeetingRoomEngine';
const ROOM_CONNECT_TIMEOUT_MS: number = 12000;

export type MeetingStateListener = (state: MeetingUiState, moderationNotice?: string, terminalDisconnect?: boolean) => void;
export type WhiteboardSceneListener = (scene: WhiteboardScene) => void;
export interface WhiteboardEditTarget {
  readonly roomGeneration: number;
  readonly boardId: string;
  readonly pageId: string;
  readonly activePageEpoch: number;
  readonly interactionEpoch: number;
}
export type QosUpdateListener = (qos: QosMetricsSnapshot) => void;
export type AudioLevelListener = (identity: string, audioLevel: number, isSpeaking: boolean) => void;
export type ViewportSyncListener = (page: number, pageSize: number, layoutMode: string) => void;
export type MeetingDisconnectNoticeListener = (reasonCode: string, message: string) => void;

export interface DeviceMediaBudgetConfig {
  videoBudget: number;
  defaultGridPageSize: number;
  sidebarLimit: number;
}

export interface ViewportPlanUpdateOptions {
  stageWidthVp?: number;
  stageHeightVp?: number;
  devicePixelRatio?: number;
  remoteVideoEnabled?: boolean;
  windowVisible?: boolean;
  pageSize?: number;
  localParticipantPresent?: boolean;
  localScreenSharePresent?: boolean;
  shareParticipantIdentity?: string;
  shareTrackSid?: string;
  detachedShareActive?: boolean;
  detachedShareWidthVp?: number;
  detachedShareHeightVp?: number;
  detachedShareParticipantIdentity?: string;
  detachedShareTrackSid?: string;
}

export interface MeetingJoinParams {
  meetingId: string;
  meetingNumber: string;
  title: string;
  livekitUrl: string;
  livekitToken: string;
  localIdentity: string;
  localName: string;
  hostIdentity: string;
  initialMicOn: boolean;
  initialCameraOn: boolean;
  e2eeEnabled: boolean;
  e2eePassphrase: string;
}

/**
 * Primary HarmonyOS NEXT meeting room controller integrating C11 Kernel & Business ABIs,
 * CameraKit, AudioKit, AVScreenCaptureRecorder, CoreSpeechKit/Whisper, and QoS telemetry.
 */
export class MeetingRoomEngine {
  private readonly context: common.Context;
  private readonly networkMonitor: SystemNetworkMonitor = new SystemNetworkMonitor();
  private readonly audioRouteController: OhosAudioRouteController = new OhosAudioRouteController();
  private readonly audioFocusController: OhosAudioFocusController = new OhosAudioFocusController();
  private cameraCapturer: OhosCameraCapturer;
  private readonly screenShareManager: OhosScreenShareManager;
  private readonly recorder: LocalMeetingRecorder;
  private readonly speechEngine: SpeechEngine = new SpeechEngine((): boolean => this.state.connected && !this.state.e2eeEnabled, true);
  private readonly offlineSpeech: OhosOfflineMeetingSpeech = new OhosOfflineMeetingSpeech();
  private readonly captionAgentController: RoomCaptionAgentController = new RoomCaptionAgentController();
  private readonly standaloneTranslationQueue: RoomAgentTranslationQueue = new RoomAgentTranslationQueue();
  private readonly transcriptAggregator: LiveTranscriptAggregator = new LiveTranscriptAggregator();
  private readonly annotationBus: AnnotationSyncBus = new AnnotationSyncBus();
  private readonly qosTracker: QosStatsTracker = new QosStatsTracker();
  private readonly crashEvidenceStore: CrashEvidenceStore;

  private lifecycleDriver: NativeSessionLifecycleDriver | null = null;
  private mediaIntentDriver: NativeMediaIntentDriver | null = null;
  private whiteboardViewportActive: boolean = false;
  private localOutputDeafened: boolean = false;
  private localPlayPausedByFocus: boolean = false;
  private readonly participantAudioGains: Map<string, number> = new Map<string, number>();
  private readonly participantLocallyMuted: Set<string> = new Set<string>();
  private nativeRoomConnectGen: number = 0;
  private mediaRecovery: MeetingMediaRecovery | null = null;
  private readonly tasks = new MeetingSessionTasks((): number => this.currentRoomGeneration);
  private remoteControlSession: NativeRemoteControlSession | null = null;
  private remoteControlViewVisible: boolean = false;
  private remoteControlForeground: boolean = true;
  private chatTransferSession: MeetingAttachmentTransfers | null = null;
  private readonly danmakuPollController: DanmakuPollController = new DanmakuPollController();
  private readonly mediaEffectsController: MediaEffectsController = new MediaEffectsController();

  private roomHandle: number = 0;
  private whiteboardHandle: number = 0;
  private trustedHostIdentity: string = '';
  private currentCoHostIdentities: Array<string> = [];
  private configuredWbAuthority: string = '';
  private configuredDanmakuPollSid: string = '';
  private activeRoomSid: string = '';
  private audioSourceHandle: number = 0;
  private attachedEffectVideoSourceHandle: number = 0;
  private readonly settingsPreviewLeases: Set<number> = new Set<number>();
  private nextSettingsPreviewLeaseId: number = 1;
  private settingsPreviewVideoSourceHandle: number = 0;
  private settingsPreviewCameraHandle: number = 0;
  private settingsPreviewFrontCamera: boolean = true;
  private settingsPreviewPreset: VideoQualityPreset = VideoQualityPreset.HD_720P;
  private settingsPreviewDisplayListener: ((displayId: number) => void) | null = null;
  private settingsPreviewOpChain: Promise<void> = Promise.resolve();
  private micTrackSid: string = '';
  private micRoomHandle: number = 0;
  private micCaptureHandle: number = 0;
  private micRequestRevision: number = 0;
  private micToggleChain: Promise<void> | null = null;
  private camToggleChain: Promise<void> | null = null;
  private frameTraceMode: FrameTraceModeUi = FrameTraceModeUi.OFF;
  private frameTraceEnablePacketTrailer: boolean = false;
  private frameTraceSampleIntervalMs: number = 0;
  private frameTraceDiagnosticDurationMs: number = 0;
  private frameTraceMaxBytesPerSec: number = 0;
  private frameTraceSfuStripVerified: boolean = false;
  private frameTraceTargetTrackSids: Array<string> = [];
  private chatSeq: number = 0;
  private chatTextDedupHandle: number = 0;
  private chatCoordinatorSessionCounter: number = 0;
  private chatDisplayOrderCounter: number = 0;
  private chatRemoteUiCounter: number = 0;
  private chatEncryptionRevision: number = 0;
  private lastE2eeKeyEpoch: number = -1;
  private currentRoomGeneration: number = 0;
  private controllerGeneration: number = 0;
  private meetingStartedAtMs: number = 0;
  private lastRecordingPath: string = '';
  private speechMode: MeetingSpeechMode = MeetingSpeechMode.OFF;
  private speechStatusText: string = '';
  private speechSegmentSeq: number = 1;
  private speechMicEpoch: number = 1;
  private captionRequestSeq: number = 0;
  private autoCaptionTriggeredForJoin: boolean = false;
  private voiceInputPcmTap: ((pcm16kMono: ArrayBuffer) => void) | null = null;
  private activeRoomTranslationOverride: RoomAgentTranslationConfig | null | undefined = undefined;
  private captionAgentCredRequester: (
    (meetingId: string, forceTakeover: boolean, targetLanguage: string) => Promise<Record<string, Object> | null>
  ) | null = null;
  private participantNameResolver: ((identity: string) => string) | null = null;
  private preLeaveTranscriptHook: ((snapshot: MeetingUiState) => void) | null = null;
  private disconnectNoticeListener: MeetingDisconnectNoticeListener | null = null;
  private viewportLayoutMode: number = 1;
  private viewportPage: number = 0;
  private viewportMaxTiles: number = 4;
  private lastAppliedViewportPlanKey: string = '';
  private viewportPageSize: number = 4;
  private viewportWidth: number = 1280;
  private viewportHeight: number = 720;
  private viewportStageWidthVp: number = 360;
  private viewportStageHeightVp: number = 640;
  private viewportStageMeasured: boolean = false;
  private viewportDevicePixelRatio: number = 2.0;
  private viewportRemoteVideoEnabled: boolean = true;
  private viewportWindowVisible: boolean = true;
  private viewportLocalParticipantPresent: boolean = true;
  private viewportLocalScreenSharePresent: boolean = false;
  private viewportShareParticipantIdentity: string = '';
  private viewportShareTrackSid: string = '';
  private viewportDetachedShareActive: boolean = false;
  private viewportDetachedShareWidthVp: number = 0;
  private viewportDetachedShareHeightVp: number = 0;
  private viewportDetachedShareParticipantIdentity: string = '';
  private viewportDetachedShareTrackSid: string = '';
  private viewportVisibleIdentities: Array<string> = [];
  private readonly roster = new MeetingParticipantRoster();

  private settings: UserSettings = createDefaultUserSettings();
  private resolvedChatApiKey: string = '';
  private resolvedSpeechApiKey: string = '';
  private resolvedTranslationApiKey: string = '';
  private state: MeetingUiState = createInitialMeetingUiState();
  private whiteboardScene: WhiteboardScene = createEmptyWhiteboardScene();
  private whiteboardEditTarget: WhiteboardEditTarget | null = null;

  private stateListeners: Array<MeetingStateListener> = [];
  private transcriptListeners: Array<TranscriptListener> = [];
  private whiteboardListeners: Array<WhiteboardSceneListener> = [];
  private qosListeners: Array<QosUpdateListener> = [];
  private audioLevelListeners: Array<AudioLevelListener> = [];
  private viewportSyncListener: ViewportSyncListener | null = null;
  private chatVersion: number = 0;
  private cachedChatSnapshotVersion: number = -1;
  private cachedChatSnapshot: Array<ChatMessage> = [];
  private lastParsedWbSnapshotJson: string = '';
  private lastParsedWbScene: WhiteboardScene | null = null;

  private readonly encoder: util.TextEncoder = new util.TextEncoder('utf-8');
  private readonly decoder: util.TextDecoder = util.TextDecoder.create('utf-8');

  constructor(context: common.Context) {
    this.context = context;
    this.cameraCapturer = new OhosCameraCapturer(context);
    this.screenShareManager = new OhosScreenShareManager((room: number): void => {
      if (room !== this.roomHandle) return;
      this.syncLocalShareState();
      this.state.errorBanner = AppStrings.get('error_share_capture');
      this.notifyState();
    });
    this.screenShareManager.onStateChanged = (): void => {
      if (this.roomHandle <= 0) return;
      this.syncLocalShareState();
      this.notifyState();
    };
    this.recorder = new LocalMeetingRecorder(`${context.filesDir}/recordings`);
    this.crashEvidenceStore = new CrashEvidenceStore(context);

    this.transcriptAggregator.addListener((segments: Array<TranscriptSegment>) => {
      this.state.transcripts = segments;
      this.notifyTranscriptListeners(segments);
    });

    this.speechEngine.setCallbacks((ev: SpeechTranscriptEvent) => {
      const segSeq: number = this.nextSpeechSeq();
      const segId: string = `speech_${segSeq}`;
      const isActiveRoomAgent: boolean = this.captionAgentController.isConnected() && !this.state.e2eeEnabled;
      const preferLocalTranslationQueue: boolean =
        !this.settings.aiPreferRoomAgentTranslation ||
        this.settings.translationWorkingMode === AiTranslationWorkingMode.LOCAL_ONLY;
      const shouldTranslateFinal: boolean =
        ev.isFinal &&
        !this.state.e2eeEnabled &&
        this.state.captionSettings.translationEnabled &&
        this.settings.translationIncludeLocalMic &&
        this.state.captionSettings.targetLanguage.trim().length > 0 &&
        (
          (isActiveRoomAgent && !preferLocalTranslationQueue && this.captionAgentController.isTranslationActive()) ||
          this.standaloneTranslationQueue.isActive()
        );

      this.transcriptAggregator.ingestSegment(
        this.state.localIdentity,
        this.findLocalDisplayName(),
        segId,
        ev.text,
        '',
        ev.language,
        Date.now(),
        ev.isFinal && !shouldTranslateFinal,
        false,
        true
      );

      if (isActiveRoomAgent) {
        const published: boolean = this.captionAgentController.publishCaption({
          language: ev.language,
          speakerIdentity: this.state.localIdentity,
          speakerName: this.findLocalDisplayName(),
          text: ev.text,
          isFinal: ev.isFinal && (!shouldTranslateFinal || preferLocalTranslationQueue),
          seq: segSeq,
          startTimeMs: Date.now(),
          endTimeMs: Date.now(),
          trackSid: this.micTrackSid,
          segmentId: segId,
          isTranslated: false,
          sourceText: '',
          sourceLanguage: ev.language
        });
        if (!published) {
          this.handlePublishCaptionFailed();
          return;
        }
        if (shouldTranslateFinal) {
          if (!preferLocalTranslationQueue && this.captionAgentController.isTranslationActive()) {
            this.captionAgentController.enqueueTranslation({
              epoch: this.currentRoomGeneration,
              revision: 0,
              speakerIdentity: this.state.localIdentity,
              trackSid: this.micTrackSid,
              segmentId: segId,
              sourceText: ev.text,
              sourceLanguage: ev.language,
              isLocal: true,
              targetLanguage: this.state.captionSettings.targetLanguage.trim()
            });
          } else if (this.standaloneTranslationQueue.isActive()) {
            this.standaloneTranslationQueue.enqueue({
              epoch: this.currentRoomGeneration,
              revision: 0,
              speakerIdentity: this.state.localIdentity,
              trackSid: this.micTrackSid,
              segmentId: segId,
              sourceText: ev.text,
              sourceLanguage: ev.language,
              isLocal: true,
              targetLanguage: this.state.captionSettings.targetLanguage.trim()
            });
          }
        }
      } else {
        if (this.state.captionSettings.enabled && this.state.connected && !this.state.e2eeEnabled && this.roomHandle > 0) {
          try {
            KernelNativeBridge.roomPublishAgentCaptionEx(this.roomHandle, {
              language: ev.language,
              speakerIdentity: this.state.localIdentity,
              speakerName: this.findLocalDisplayName(),
              text: ev.text,
              isFinal: ev.isFinal && !shouldTranslateFinal,
              seq: segSeq,
              startTimeMs: Date.now(),
              endTimeMs: Date.now(),
              segmentId: segId
            });
          } catch (err) {
            CohavoraLogger.warn(LOG_TAG, 'publishLocalCaptionEx', err as Object);
          }
        }
        if (shouldTranslateFinal && this.standaloneTranslationQueue.isActive()) {
          this.standaloneTranslationQueue.enqueue({
            epoch: this.currentRoomGeneration,
            revision: 0,
            speakerIdentity: this.state.localIdentity,
            trackSid: this.micTrackSid,
            segmentId: segId,
            sourceText: ev.text,
            sourceLanguage: ev.language,
            isLocal: true,
            targetLanguage: this.state.captionSettings.targetLanguage.trim()
          });
        }
      }
    }, (): void => {
      if (this.speechMode !== MeetingSpeechMode.STARTING && this.state.captionSettings.enabled &&
        !this.speechEngine.isRunning() && !this.offlineSpeech.isRunning()) {
        this.state.captionSettings.enabled = false;
        this.speechMode = MeetingSpeechMode.OFF;
        this.syncMicSpeechPcmCallback();
        this.notifyState();
      }
    });
  }

  private resolveDesiredHardware3A(): boolean {
    if (this.audioSourceHandle > 0) {
      const dir: NativePlatform3aDirective | null =
        this.mediaEffectsController.get3aDirectiveForCapturer(this.audioSourceHandle);
      if (dir !== null) {
        return (
          (this.settings.echoCancellation && dir.keepPlatformAec) ||
          (!dir.disablePlatformNs && this.settings.noiseSuppression) ||
          (this.settings.autoGainControl && dir.keepPlatformAgc)
        );
      }
    }
    return this.settings.echoCancellation || this.settings.noiseSuppression || this.settings.autoGainControl;
  }

  private readCachedProfileSecret(storageKey: string): string {
    try {
      return AiSecretStore.getShared(this.context).getCachedSecret(storageKey).trim();
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'readCachedProfileSecret', err as Object);
      return '';
    }
  }

  private resolveActiveChatProfile(settings: UserSettings): AiAgentProfile {
    const list: Array<AiAgentProfile> = settings.aiProfiles;
    const activeId: string = (settings.activeAiProfileId ?? '').trim();
    for (let i: number = 0; i < list.length; i++) {
      if (list[i].id === activeId) {
        return list[i];
      }
    }
    if (list.length > 0) {
      return list[0];
    }
    const fallback: AiAgentProfile = createDefaultAiAgentProfile(DEFAULT_AI_AGENT_PROFILE_ID);
    fallback.endpointUrl = settings.assistantEndpointUrl;
    fallback.model = settings.assistantModel.trim().length > 0 ? settings.assistantModel.trim() : 'gpt-4o-mini';
    return fallback;
  }

  private resolveActiveSpeechProfile(settings: UserSettings): AiSpeechProfile {
    const list: Array<AiSpeechProfile> = settings.aiSpeechProfiles;
    const activeId: string = (settings.activeAiSpeechProfileId ?? '').trim();
    for (let i: number = 0; i < list.length; i++) {
      if (list[i].id === activeId) {
        return list[i];
      }
    }
    if (list.length > 0) {
      return list[0];
    }
    const fallback: AiSpeechProfile = createDefaultAiSpeechProfile(DEFAULT_AI_SPEECH_PROFILE_ID);
    fallback.endpointUrl = settings.whisperFallbackUrl;
    return fallback;
  }

  private resolveTranslationProfile(settings: UserSettings): AiAgentProfile {
    const wantedId: string = (settings.translationProfileId ?? '').trim();
    if (wantedId.length > 0) {
      const list: Array<AiAgentProfile> = settings.aiProfiles;
      for (let i: number = 0; i < list.length; i++) {
        if (list[i].id === wantedId) {
          return list[i];
        }
      }
    }
    return this.resolveActiveChatProfile(settings);
  }

  private resolveTranslationApiKey(
    settings: UserSettings,
    transProfile: AiAgentProfile,
    activeChat: AiAgentProfile
  ): string {
    if (this.resolvedTranslationApiKey.trim().length > 0) {
      return this.resolvedTranslationApiKey.trim();
    }
    if (transProfile.id === activeChat.id && this.resolvedChatApiKey.trim().length > 0) {
      return this.resolvedChatApiKey.trim();
    }
    const cached: string = this.readCachedProfileSecret(AiSecretStore.chatKey(transProfile.id));
    if (cached.length > 0) {
      return cached;
    }
    if (transProfile.id === activeChat.id) {
      return settings.assistantApiKey.trim();
    }
    return '';
  }

  private resolveEffectiveTranslateTarget(settings: UserSettings): string {
    const stateTarget: string = this.state.captionSettings.targetLanguage.trim();
    if (stateTarget.length > 0) {
      return stateTarget;
    }
    const settingsTarget: string = settings.copilotTranslateTargetLang.trim();
    return settingsTarget.length > 0 ? settingsTarget : 'zh-CN';
  }

  private computeTranslationRefreshSignature(settings: UserSettings, targetLang: string): string {
    const transProfile: AiAgentProfile = this.resolveTranslationProfile(settings);
    const activeChat: AiAgentProfile = this.resolveActiveChatProfile(settings);
    const key: string = this.resolveTranslationApiKey(settings, transProfile, activeChat);
    const endpointUrl: string = transProfile.endpointUrl.trim().length > 0
      ? transProfile.endpointUrl.trim()
      : settings.assistantEndpointUrl.trim();
    const overrideModel: string = (settings.translationModelOverride ?? '').trim();
    const baseModel: string = transProfile.model.trim().length > 0
      ? transProfile.model.trim()
      : settings.assistantModel.trim();
    const model: string = overrideModel.length > 0 ? overrideModel : baseModel;
    return [
      settings.copilotTranslateEnabled ? '1' : '0',
      targetLang.trim(),
      settings.translationWorkingMode,
      settings.aiPreferRoomAgentTranslation ? '1' : '0',
      settings.translationIncludeLocalMic ? '1' : '0',
      transProfile.id,
      transProfile.protocol,
      endpointUrl,
      model,
      settings.translationSystemPrompt ?? '',
      String(transProfile.connectTimeoutMs),
      String(transProfile.idleTimeoutMs),
      JSON.stringify(transProfile.customHeaders),
      key
    ].join('|');
  }

  public getResolvedChatApiKey(): string {
    return this.resolvedChatApiKey;
  }

  public applySettings(
    next: UserSettings,
    chatSecret?: string,
    speechSecret?: string,
    translationSecret?: string
  ): void {
    const prevSettings: UserSettings = this.settings;
    const prevTargetLang: string = this.resolveEffectiveTranslateTarget(prevSettings);
    const prevTransSig: string = this.computeTranslationRefreshSignature(prevSettings, prevTargetLang);

    const activeChat: AiAgentProfile = this.resolveActiveChatProfile(next);
    const activeSpeech: AiSpeechProfile = this.resolveActiveSpeechProfile(next);
    const transProfile: AiAgentProfile = this.resolveTranslationProfile(next);

    if (chatSecret !== undefined) {
      this.resolvedChatApiKey = chatSecret.trim();
    } else if (next.assistantApiKey.trim().length > 0) {
      this.resolvedChatApiKey = next.assistantApiKey.trim();
    } else {
      this.resolvedChatApiKey = this.readCachedProfileSecret(AiSecretStore.chatKey(activeChat.id));
    }

    if (speechSecret !== undefined) {
      this.resolvedSpeechApiKey = speechSecret.trim();
    } else if (next.whisperFallbackApiKey.trim().length > 0) {
      this.resolvedSpeechApiKey = next.whisperFallbackApiKey.trim();
    } else {
      this.resolvedSpeechApiKey = this.readCachedProfileSecret(AiSecretStore.speechKey(activeSpeech.id));
    }

    if (translationSecret !== undefined) {
      this.resolvedTranslationApiKey = translationSecret.trim();
    } else if ((next.translationProfileId ?? '').trim().length > 0 && transProfile.id !== activeChat.id) {
      this.resolvedTranslationApiKey = this.readCachedProfileSecret(AiSecretStore.chatKey(transProfile.id));
    } else {
      this.resolvedTranslationApiKey = this.resolvedChatApiKey;
    }

    this.settings = next;
    this.audioRouteController.setPreferredSpeakerDefault(next.speakerDefaultOn);

    if (next.aiSpeechSourceMode === AiSpeechSourceMode.FOLLOW_CHAT) {
      const chatEp: string = activeChat.endpointUrl.trim().length > 0
        ? activeChat.endpointUrl.trim()
        : next.assistantEndpointUrl.trim();
      const suggested: Array<string> = AiModelCapabilitiesResolver.suggestedSpeechModelsForEndpoint(chatEp);
      const speechModel: string = suggested.length > 0 ? suggested[0] : 'whisper-1';
      this.speechEngine.configureWhisperProfile({
        endpointUrl: chatEp,
        apiKey: this.resolvedChatApiKey,
        model: speechModel,
        language: 'auto',
        prompt: '',
        customHeaders: activeChat.customHeaders,
        vadEnabled: next.aiVadAutoSegment,
        vadThresholdDb: next.aiVadThresholdDb,
        vadSilenceCommitMs: next.aiVadSilenceCommitMs,
        connectTimeoutMs: activeChat.connectTimeoutMs,
        idleTimeoutMs: activeChat.idleTimeoutMs
      });
    } else {
      const speechEp: string = activeSpeech.endpointUrl.trim().length > 0
        ? activeSpeech.endpointUrl.trim()
        : next.whisperFallbackUrl.trim();
      const suggested: Array<string> = AiModelCapabilitiesResolver.suggestedSpeechModelsForEndpoint(speechEp);
      const speechModel: string = activeSpeech.model.trim().length > 0
        ? activeSpeech.model.trim()
        : (suggested.length > 0 ? suggested[0] : 'whisper-1');
      this.speechEngine.configureWhisperProfile({
        endpointUrl: speechEp,
        apiKey: this.resolvedSpeechApiKey,
        model: speechModel,
        language: activeSpeech.language,
        prompt: activeSpeech.prompt,
        customHeaders: activeSpeech.customHeaders,
        vadEnabled: next.aiVadAutoSegment,
        vadThresholdDb: next.aiVadThresholdDb,
        vadSilenceCommitMs: next.aiVadSilenceCommitMs,
        connectTimeoutMs: activeSpeech.connectTimeoutMs,
        idleTimeoutMs: activeSpeech.idleTimeoutMs
      });
    }
    this.speechEngine.configureVad(
      next.aiVadAutoSegment,
      next.aiVadThresholdDb,
      next.aiVadSilenceCommitMs
    );

    if (this.micCaptureHandle > 0) {
      try {
        KernelNativeBridge.micCaptureSetHardware3A(this.micCaptureHandle, this.resolveDesiredHardware3A());
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'micCaptureSetHardware3A', err as Object);
      }
    }

    const codecChanged: boolean =
      prevSettings.videoEncoderMode !== next.videoEncoderMode ||
      prevSettings.videoCodecPreference !== next.videoCodecPreference;
    if (
      codecChanged &&
      this.roomHandle > 0 &&
      (this.cameraCapturer.isActive() || this.screenShareManager.isSharing())
    ) {
      const modeName: string =
        next.videoEncoderMode === VideoEncoderMode.HARDWARE_FIRST
          ? 'ohos_avcodec'
          : (next.videoEncoderMode === VideoEncoderMode.SOFTWARE_ONLY ? 'software' : 'auto');
      this.state.errorBanner = AppStrings.format(
        'media_codec_pref_switched_banner',
        `${next.videoCodecPreference.toUpperCase()} · ${modeName}`
      );
      this.notifyState();
    }

    let captionSettingsUpdated: boolean = false;
    let nextTranslationEnabled: boolean = this.state.captionSettings.translationEnabled;
    let nextTargetLang: string = this.state.captionSettings.targetLanguage;
    if (prevSettings.copilotTranslateEnabled !== next.copilotTranslateEnabled) {
      nextTranslationEnabled = next.copilotTranslateEnabled;
      captionSettingsUpdated = true;
    }
    if (
      prevSettings.copilotTranslateTargetLang !== next.copilotTranslateTargetLang &&
      next.copilotTranslateTargetLang.trim().length > 0
    ) {
      nextTargetLang = next.copilotTranslateTargetLang.trim();
      captionSettingsUpdated = true;
    }
    if (captionSettingsUpdated) {
      this.state.captionSettings = {
        enabled: this.state.captionSettings.enabled,
        sourceLanguage: this.state.captionSettings.sourceLanguage,
        translationEnabled: nextTranslationEnabled,
        targetLanguage: nextTargetLang,
        fontSizeSp: this.state.captionSettings.fontSizeSp
      };
      this.notifyState();
    }

    const effectiveTargetLang: string = this.resolveEffectiveTranslateTarget(next);
    const nextTransSig: string = this.computeTranslationRefreshSignature(next, effectiveTargetLang);
    if (nextTransSig !== prevTransSig && this.state.captionSettings.enabled && !this.state.e2eeEnabled) {
      this.rebuildRoomAgentTranslation(this.activeRoomTranslationOverride);
    }
  }

  private markChatMutated(): void {
    this.chatVersion += 1;
    this.state.chatVersion = this.chatVersion;
  }

  private getSharedChatSnapshot(): Array<ChatMessage> {
    if (this.cachedChatSnapshotVersion !== this.chatVersion) {
      this.cachedChatSnapshot = cloneChatMessages(this.state.chatMessages);
      this.cachedChatSnapshotVersion = this.chatVersion;
    }
    return this.cachedChatSnapshot;
  }

  public getState(): MeetingUiState {
    return cloneMeetingUiState(this.state, this.getSharedChatSnapshot());
  }

  public getRoomHandle(): number {
    return this.roomHandle;
  }

  public getWhiteboardScene(): WhiteboardScene {
    return this.whiteboardScene;
  }

  public getLatestQos(): QosMetricsSnapshot {
    return this.qosTracker.getLatest();
  }

  public getQosHistory(): Array<QosMetricsSnapshot> {
    return this.qosTracker.getHistory();
  }

  public getMeetingStartedAtMs(): number {
    return this.meetingStartedAtMs;
  }

  public getLastRecordingPath(): string {
    const activePath: string = this.recorder.getStatus().outputPath;
    if (activePath.length > 0) {
      this.lastRecordingPath = activePath;
    }
    return this.lastRecordingPath;
  }

  public getRecentCrashRecords(): Array<CrashEvidenceRecord> {
    return this.crashEvidenceStore.loadRecent();
  }

  public buildDiagnosticsExportJson(serverUrl: string): string {
    const rawCrashes: Array<CrashEvidenceRecord> = this.crashEvidenceStore.loadRecent();
    const safeCrashes: Array<CrashEvidenceRecord> = [];
    for (let i: number = 0; i < rawCrashes.length; i++) {
      const r: CrashEvidenceRecord = rawCrashes[i];
      safeCrashes.push({
        recordedAtMs: r.recordedAtMs,
        category: SafeLogRedactor.redactText(r.category),
        summary: SafeLogRedactor.redactText(r.summary),
        details: SafeLogRedactor.redactText(r.details)
      });
    }
    const snap: QosMetricsSnapshot = this.qosTracker.getLatest();
    const ftParsed: FrameTraceSnapshotUi | null = FrameTraceSnapshotParser.parse(this.getFrameTraceSnapshotJson());
    const ftObj: Record<string, Object | null> | null =
      ftParsed !== null && ftParsed.hasData ? FrameTraceSnapshotParser.toSanitizedJson(ftParsed) : null;
    const ftSummary: string = ftParsed !== null && ftParsed.hasData
      ? `mode=${frameTraceModeWireName(ftParsed.mode)} gate=${ftParsed.trailerGate} tracks=${ftParsed.tracks.length}`
      : '';
    const out: Record<string, Object> = {};
    out['exportedAtMs'] = Date.now();
    out['meetingRef'] = this.state.meetingId.length > 0 ? CohavoraLogger.ref(this.state.meetingId) : 'none';
    out['meetingNumberRef'] =
      this.state.meetingNumber.length > 0 ? CohavoraLogger.ref(this.state.meetingNumber) : 'none';
    out['redactedSummary'] = DiagnosticsSupport.buildRedactedReport(
      serverUrl,
      this.state.meetingId,
      snap,
      safeCrashes,
      ftSummary
    );
    out['latestQos'] = DiagnosticsSupport.buildRedactedQosObject(snap);
    out['qosHistoryCount'] = this.qosTracker.getHistory().length;
    out['mediaPlanSummary'] = SafeLogRedactor.redactText(this.getMediaPlanSummaryJson());
    out['recentCrashCount'] = safeCrashes.length;
    out['recentCrashes'] = safeCrashes;
    if (ftObj !== null) {
      out['frameTrace'] = ftObj as Object;
    }
    return JSON.stringify(out);
  }

  public getFrameTraceMode(): FrameTraceModeUi {
    return this.frameTraceMode;
  }

  public isFrameTracePacketTrailerEnabled(): boolean {
    return this.frameTraceEnablePacketTrailer;
  }

  private syncVideoPublisherFrameMetadataFlags(): void {
    const flags: number = this.frameTraceEnablePacketTrailer ? KERNEL_FRAME_META_FRAME_ID : 0;
    this.cameraCapturer.setFrameMetadataFlags(flags);
    this.screenShareManager.setFrameMetadataFlags(flags);
  }

  private buildNativeFrameTraceConfig(): NativeFrameTraceConfig {
    return {
      mode: this.frameTraceMode,
      sampleIntervalMs: this.frameTraceSampleIntervalMs,
      diagnosticDurationMs: this.frameTraceDiagnosticDurationMs,
      maxBytesPerSec: this.frameTraceMaxBytesPerSec,
      sfuTrailerStripVerified: this.frameTraceSfuStripVerified,
      targetTrackSids: this.frameTraceTargetTrackSids.slice(0)
    };
  }

  public setFrameTraceConfig(
    mode: number,
    enablePacketTrailer: boolean = mode !== 0,
    sampleIntervalMs: number = 0,
    diagnosticDurationMs: number = 0,
    maxBytesPerSec: number = 0,
    sfuTrailerStripVerified: boolean = false,
    targetTrackSids: Array<string> = []
  ): FrameTraceApplyResult {
    if (
      !Number.isInteger(mode) || mode < 0 || mode > 2 ||
      !Number.isInteger(sampleIntervalMs) || sampleIntervalMs < 0 || sampleIntervalMs > 0xFFFFFFFF ||
      !Number.isInteger(diagnosticDurationMs) || diagnosticDurationMs < 0 || diagnosticDurationMs > 0xFFFFFFFF ||
      !Number.isInteger(maxBytesPerSec) || maxBytesPerSec < 0 || maxBytesPerSec > 0xFFFFFFFF ||
      targetTrackSids.length > 2
    ) {
      return { status: 1, applied: false };
    }
    for (let i: number = 0; i < targetTrackSids.length; i++) {
      if (!FrameTraceSnapshotParser.isSafeOpaqueSid(targetTrackSids[i])) {
        return { status: 1, applied: false };
      }
    }
    this.frameTraceMode = frameTraceModeFromWire(mode);
    this.frameTraceEnablePacketTrailer = enablePacketTrailer;
    this.frameTraceSampleIntervalMs = sampleIntervalMs;
    this.frameTraceDiagnosticDurationMs = diagnosticDurationMs;
    this.frameTraceMaxBytesPerSec = maxBytesPerSec;
    this.frameTraceSfuStripVerified = sfuTrailerStripVerified;
    this.frameTraceTargetTrackSids = targetTrackSids.slice(0);
    this.syncVideoPublisherFrameMetadataFlags();

    const activeRoom: number = this.roomHandle;
    if (activeRoom <= 0) {
      return { status: 0, applied: false };
    }
    try {
      const rc: number = KernelNativeBridge.roomSetFrameTraceConfig(activeRoom, this.buildNativeFrameTraceConfig());
      return { status: rc, applied: rc === 0 };
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'setFrameTraceConfig', err as Object);
      return { status: 1, applied: false };
    }
  }

  public getFrameTraceSnapshotJson(): string | null {
    const activeRoom: number = this.roomHandle;
    if (activeRoom <= 0) {
      return null;
    }
    try {
      return KernelNativeBridge.roomGetFrameTraceSnapshot(activeRoom);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'readFrameTraceSnapshot', err as Object);
      return null;
    }
  }

  public readParsedFrameTraceSnapshot(): FrameTraceSnapshotUi | null {
    const raw: string | null = this.getFrameTraceSnapshotJson();
    const parsed: FrameTraceSnapshotUi | null = FrameTraceSnapshotParser.parse(raw);
    if (parsed !== null && parsed.mode === FrameTraceModeUi.OFF && this.frameTraceMode === FrameTraceModeUi.DIAGNOSTIC) {
      this.frameTraceMode = FrameTraceModeUi.OFF;
    }
    return parsed;
  }

  public setDisconnectNoticeListener(listener: MeetingDisconnectNoticeListener | null): void {
    this.disconnectNoticeListener = listener;
  }

  public getAudioRouteController(): OhosAudioRouteController {
    return this.audioRouteController;
  }

  public setAudioOutputDeafened(deafened: boolean): void {
    const prev: boolean = this.localOutputDeafened === true;
    this.localOutputDeafened = deafened;
    if (this.roomHandle > 0) {
      this.audioRouteController.setAudioOutputMuted(
        this.roomHandle,
        this.localPlayPausedByFocus || this.localOutputDeafened
      );
      this.applyAllParticipantsHardwareAudioToRoom(prev !== deafened);
    }
  }

  public isAudioOutputDeafened(): boolean {
    return this.localOutputDeafened;
  }

  public setParticipantLocalAudioGain(
    participantIdentity: string,
    volumePercent: number,
    locallyMuted: boolean
  ): void {
    const cleanId: string = participantIdentity.trim();
    if (cleanId.length === 0 || !this.participantAudioGains || !this.participantLocallyMuted) {
      return;
    }
    const clamped: number = BusinessNativeBridge.guildClampParticipantVolumePercent(volumePercent);
    if (clamped === 100) {
      this.participantAudioGains.delete(cleanId);
    } else {
      this.participantAudioGains.set(cleanId, clamped);
    }
    if (locallyMuted) {
      this.participantLocallyMuted.add(cleanId);
    } else {
      this.participantLocallyMuted.delete(cleanId);
    }
    this.applyParticipantHardwareAudioToRoom(cleanId, true);
  }

  public getParticipantLocalVolumePercent(participantIdentity: string): number {
    if (!this.participantAudioGains) {
      return 100;
    }
    const v: number | undefined = this.participantAudioGains.get(participantIdentity.trim());
    return v !== undefined ? v : 100;
  }

  public isParticipantLocallyMuted(participantIdentity: string): boolean {
    if (!this.participantLocallyMuted) {
      return false;
    }
    return this.participantLocallyMuted.has(participantIdentity.trim());
  }

  public clearParticipantLocalAudioGains(): void {
    if (!this.participantAudioGains && !this.participantLocallyMuted) {
      return;
    }
    const resetTargets: Set<string> = new Set<string>();
    if (this.participantAudioGains) {
      this.participantAudioGains.forEach((_pct: number, uid: string): void => {
        resetTargets.add(uid);
      });
      this.participantAudioGains.clear();
    }
    if (this.participantLocallyMuted) {
      this.participantLocallyMuted.forEach((uid: string): void => {
        resetTargets.add(uid);
      });
      this.participantLocallyMuted.clear();
    }
    if (this.roomHandle > 0) {
      resetTargets.forEach((uid: string): void => {
        this.applyParticipantHardwareAudioToRoom(uid, true);
      });
    }
  }

  private applyParticipantHardwareAudioToRoom(
    participantIdentity: string,
    forceDefaultSync: boolean = false
  ): void {
    if (this.roomHandle <= 0 || typeof participantIdentity !== 'string') {
      return;
    }
    const cleanId: string = participantIdentity.trim();
    const localId: string =
      this.state && typeof this.state.localIdentity === 'string' ? this.state.localIdentity : '';
    if (cleanId.length === 0 || (localId.length > 0 && cleanId === localId)) {
      return;
    }
    const clampedPct: number = this.getParticipantLocalVolumePercent(cleanId);
    const effectiveMuted: boolean =
      this.isParticipantLocallyMuted(cleanId) || this.localOutputDeafened === true;
    if (!forceDefaultSync && clampedPct === 100 && !effectiveMuted) {
      return;
    }
    const linearGain: number =
      clampedPct === 100
        ? 1.0
        : BusinessNativeBridge.guildParticipantVolumeToLinearGain(clampedPct);
    try {
      KernelNativeBridge.roomSetParticipantVolume(this.roomHandle, cleanId, linearGain);
      KernelNativeBridge.roomSetParticipantMuted(this.roomHandle, cleanId, effectiveMuted);
    } catch (err) {
      CohavoraLogger.debug(
        LOG_TAG,
        'applyParticipantHardwareAudioToRoom',
        CohavoraLogger.formatSafeError(err as Object)
      );
    }
  }

  private applyAllParticipantsHardwareAudioToRoom(forceDefaultSync: boolean = false): void {
    if (this.roomHandle <= 0) {
      return;
    }
    const gainsSize: number = this.participantAudioGains ? this.participantAudioGains.size : 0;
    const mutedSize: number = this.participantLocallyMuted ? this.participantLocallyMuted.size : 0;
    if (
      !forceDefaultSync &&
      gainsSize === 0 &&
      mutedSize === 0 &&
      this.localOutputDeafened !== true
    ) {
      return;
    }
    const targets: Set<string> = new Set<string>();
    const list: Array<ParticipantUiState> | undefined = this.state ? this.state.participants : undefined;
    if (Array.isArray(list)) {
      for (let i: number = 0; i < list.length; i++) {
        const p: ParticipantUiState = list[i];
        if (p && !p.isLocal && typeof p.identity === 'string' && p.identity.trim().length > 0) {
          targets.add(p.identity.trim());
        }
      }
    }
    if (this.participantAudioGains) {
      this.participantAudioGains.forEach((_pct: number, uid: string): void => {
        if (uid.trim().length > 0) {
          targets.add(uid.trim());
        }
      });
    }
    if (this.participantLocallyMuted) {
      this.participantLocallyMuted.forEach((uid: string): void => {
        if (uid.trim().length > 0) {
          targets.add(uid.trim());
        }
      });
    }
    targets.forEach((uid: string): void => {
      this.applyParticipantHardwareAudioToRoom(uid, forceDefaultSync);
    });
  }

  public getAnnotationBus(): AnnotationSyncBus {
    return this.annotationBus;
  }

  public getScreenShareManager(): OhosScreenShareManager {
    return this.screenShareManager;
  }

  public getDanmakuPollController(): DanmakuPollController {
    return this.danmakuPollController;
  }

  public getMediaEffectsController(): MediaEffectsController {
    return this.mediaEffectsController;
  }

  public ensureMediaEffectsRuntimeBound(): void {
    KernelNativeBridge.ensureRuntimeInitialized();
    const packDir: string = `${this.context.filesDir}/model_packs`;
    if (!this.mediaEffectsController.getState().runtimeBound) {
      this.mediaEffectsController.bindRuntime(this.state.e2eeEnabled, packDir);
      this.mediaEffectsController.configureVisionPackDownload(
        BUILTIN_VISION_EFFECT_PACK_ID,
        'https://github.com/a980374208/Cohavora/releases/latest/download/cohavora.vision.effects.mslite.v1.chvpack',
        `${packDir}/cohavora.vision.effects.mslite.v1.chvpack`
      );
    } else {
      this.mediaEffectsController.setE2eeRequired(this.state.e2eeEnabled);
    }
  }

  public bindXComponentVideoSource(
    xcomponentId: string,
    videoSourceHandle: number = this.cameraCapturer.getVideoSourceHandle()
  ): boolean {
    if (xcomponentId.trim().length === 0) {
      return false;
    }
    try {
      const srcExt: Object | null = videoSourceHandle > 0
        ? KernelNativeBridge.resolveExternalHandle('xcomponentBindVideoSource', videoSourceHandle)
        : null;
      return KernelNativeBridge
        .requireNativeModule('xcomponentBindVideoSource')
        .xcomponentBindVideoSource(xcomponentId, srcExt);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'xcomponentBindVideoSource', err as Object);
      return false;
    }
  }

  private attachLocalCameraEffectsSource(): void {
    const srcHandle: number = this.cameraCapturer.getVideoSourceHandle();
    if (srcHandle <= 0) {
      return;
    }
    if (this.attachedEffectVideoSourceHandle > 0 && this.attachedEffectVideoSourceHandle !== srcHandle) {
      this.detachLocalCameraEffectsSource();
    }
    this.ensureMediaEffectsRuntimeBound();
    if (this.attachedEffectVideoSourceHandle !== srcHandle) {
      if (this.mediaEffectsController.attachVideoSource(srcHandle)) {
        this.attachedEffectVideoSourceHandle = srcHandle;
      }
    }
  }

  private detachLocalCameraEffectsSource(): void {
    const prev: number = this.attachedEffectVideoSourceHandle;
    this.attachedEffectVideoSourceHandle = 0;
    if (prev > 0) {
      this.mediaEffectsController.detachVideoSource(prev);
    }
  }

  public isSettingsCameraPreviewActive(): boolean {
    return this.settingsPreviewCameraHandle > 0 && this.settingsPreviewVideoSourceHandle > 0;
  }

  public isSettingsPreviewFrontCamera(): boolean {
    return this.settingsPreviewFrontCamera;
  }

  private readSettingsPreviewRotationDeg(): number {
    try {
      const d = display.getDefaultDisplaySync();
      const rot: number = d.rotation;
      if (rot === 1) return 90;
      if (rot === 2) return 180;
      if (rot === 3) return 270;
      return 0;
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'readSettingsPreviewRotation', CohavoraLogger.formatSafeError(err as Object));
      return 0;
    }
  }

  private applySettingsPreviewDisplayRotation(): void {
    if (this.settingsPreviewCameraHandle <= 0) {
      return;
    }
    const deg: number = this.readSettingsPreviewRotationDeg();
    try {
      KernelNativeBridge.cameraCaptureSetDisplayRotation(this.settingsPreviewCameraHandle, deg);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'applySettingsPreviewRotation', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  private registerSettingsPreviewDisplayObserver(): void {
    this.applySettingsPreviewDisplayRotation();
    if (this.settingsPreviewDisplayListener !== null) {
      return;
    }
    const listener = (_displayId: number): void => {
      this.applySettingsPreviewDisplayRotation();
    };
    this.settingsPreviewDisplayListener = listener;
    try {
      display.on('change', listener);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'registerSettingsPreviewDisplay', CohavoraLogger.formatSafeError(err as Object));
      this.settingsPreviewDisplayListener = null;
    }
  }

  private unregisterSettingsPreviewDisplayObserver(): void {
    if (this.settingsPreviewDisplayListener !== null) {
      try {
        display.off('change', this.settingsPreviewDisplayListener);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'unregisterSettingsPreviewDisplay', CohavoraLogger.formatSafeError(err as Object));
      }
      this.settingsPreviewDisplayListener = null;
    }
  }

  private teardownSettingsPreviewPipeline(): void {
    this.unregisterSettingsPreviewDisplayObserver();
    const camH: number = this.settingsPreviewCameraHandle;
    this.settingsPreviewCameraHandle = 0;
    if (camH > 0) {
      try {
        KernelNativeBridge.cameraCaptureStop(camH);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'teardownSettingsPreview.stopCam', CohavoraLogger.formatSafeError(err as Object));
      }
      try {
        KernelNativeBridge.cameraCaptureDestroy(camH);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'teardownSettingsPreview.destroyCam', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    const srcH: number = this.settingsPreviewVideoSourceHandle;
    this.settingsPreviewVideoSourceHandle = 0;
    if (srcH > 0) {
      if (this.attachedEffectVideoSourceHandle === srcH) {
        this.attachedEffectVideoSourceHandle = 0;
      }
      this.mediaEffectsController.detachVideoSource(srcH);
      try {
        KernelNativeBridge.videoSourceDestroy(srcH);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'teardownSettingsPreview.destroySrc', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  private startSettingsPreviewPipeline(frontCamera: boolean, preset: VideoQualityPreset): boolean {
    this.teardownSettingsPreviewPipeline();
    const dims: CameraCaptureDimensions = dimensionsForPreset(preset);
    let srcHandle: number = 0;
    let camHandle: number = 0;
    try {
      KernelNativeBridge.ensureRuntimeInitialized();
      srcHandle = KernelNativeBridge.videoSourceCreate({
        width: dims.width,
        height: dims.height,
        fps: dims.fps,
        format: KernelVideoFormat.NV21
      });
      if (srcHandle <= 0) {
        return false;
      }
      this.settingsPreviewVideoSourceHandle = srcHandle;
      this.ensureMediaEffectsRuntimeBound();
      if (this.mediaEffectsController.attachVideoSource(srcHandle)) {
        this.attachedEffectVideoSourceHandle = srcHandle;
      }
      camHandle = KernelNativeBridge.cameraCaptureCreate(
        {
          width: dims.width,
          height: dims.height,
          fps: dims.fps,
          frontCamera: frontCamera
        },
        srcHandle,
        (_stateCode: number, _errorCode: number): void => {}
      );
      if (camHandle <= 0 || !KernelNativeBridge.cameraCaptureStart(camHandle)) {
        if (camHandle > 0) {
          try { KernelNativeBridge.cameraCaptureStop(camHandle); } catch (_) {}
          try { KernelNativeBridge.cameraCaptureDestroy(camHandle); } catch (_) {}
        }
        this.teardownSettingsPreviewPipeline();
        return false;
      }
      this.settingsPreviewCameraHandle = camHandle;
      this.settingsPreviewFrontCamera = frontCamera;
      this.settingsPreviewPreset = preset;
      this.registerSettingsPreviewDisplayObserver();
      return true;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'startSettingsPreviewPipeline', err as Object);
      if (camHandle > 0 && camHandle !== this.settingsPreviewCameraHandle) {
        try { KernelNativeBridge.cameraCaptureStop(camHandle); } catch (_) {}
        try { KernelNativeBridge.cameraCaptureDestroy(camHandle); } catch (_) {}
      }
      this.teardownSettingsPreviewPipeline();
      return false;
    }
  }

  public async acquireSettingsCameraPreview(
    frontCamera: boolean,
    preset: VideoQualityPreset = VideoQualityPreset.HD_720P,
    requestPermission: boolean = true
  ): Promise<number> {
    let resultLease: number = 0;
    const nextRun: Promise<void> = this.settingsPreviewOpChain.then(async (): Promise<void> => {
      if (this.roomHandle > 0 && this.state.cameraEnabled) {
        resultLease = 0;
        return;
      }
      if (requestPermission) {
        const granted: boolean = await OhosCameraCapturer.ensureCameraPermission(this.context);
        if (!granted) {
          resultLease = -1;
          return;
        }
      }
      if (this.roomHandle > 0 && this.state.cameraEnabled) {
        resultLease = 0;
        return;
      }
      if (this.isSettingsCameraPreviewActive()) {
        if (this.settingsPreviewFrontCamera !== frontCamera &&
          !this.switchSettingsPreviewCameraInternal(frontCamera)) return;
      } else {
        const ok: boolean = this.startSettingsPreviewPipeline(frontCamera, preset);
        if (!ok) {
          resultLease = 0;
          return;
        }
      }
      const leaseId: number = this.nextSettingsPreviewLeaseId;
      this.nextSettingsPreviewLeaseId += 1;
      this.settingsPreviewLeases.add(leaseId);
      resultLease = leaseId;
    });
    this.settingsPreviewOpChain = nextRun.catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'settingsPreviewAcquireChain', err);
    });
    await nextRun;
    return resultLease;
  }

  public async releaseSettingsCameraPreview(leaseId: number): Promise<void> {
    if (leaseId <= 0) {
      return;
    }
    const nextRun: Promise<void> = this.settingsPreviewOpChain.then(async (): Promise<void> => {
      this.settingsPreviewLeases.delete(leaseId);
      if (this.settingsPreviewLeases.size === 0) {
        this.teardownSettingsPreviewPipeline();
      }
    });
    this.settingsPreviewOpChain = nextRun.catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'settingsPreviewReleaseChain', err);
    });
    await nextRun;
  }

  private switchSettingsPreviewCameraInternal(frontCamera: boolean): boolean {
    if (!this.isSettingsCameraPreviewActive()) {
      return false;
    }
    if (this.settingsPreviewFrontCamera === frontCamera) {
      return true;
    }
    try {
      const switched: boolean = KernelNativeBridge.cameraCaptureSwitchFacing(
        this.settingsPreviewCameraHandle,
        frontCamera
      );
      if (switched) {
        this.settingsPreviewFrontCamera = frontCamera;
        this.applySettingsPreviewDisplayRotation();
        return true;
      }
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'switchSettingsPreviewFacing', CohavoraLogger.formatSafeError(err as Object));
    }
    return this.startSettingsPreviewPipeline(frontCamera, this.settingsPreviewPreset);
  }

  public async switchSettingsPreviewCamera(frontCamera: boolean): Promise<boolean> {
    let ok: boolean = false;
    const nextRun: Promise<void> = this.settingsPreviewOpChain.then(async (): Promise<void> => {
      ok = this.switchSettingsPreviewCameraInternal(frontCamera);
    });
    this.settingsPreviewOpChain = nextRun.catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'settingsPreviewSwitchChain', err);
    });
    await nextRun;
    return ok;
  }

  public async stopAllSettingsCameraPreviews(): Promise<void> {
    const nextRun: Promise<void> = this.settingsPreviewOpChain.then(async (): Promise<void> => {
      this.settingsPreviewLeases.clear();
      this.teardownSettingsPreviewPipeline();
    });
    this.settingsPreviewOpChain = nextRun.catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'settingsPreviewStopAllChain', err);
    });
    await nextRun;
  }

  private ensureDanmakuPollConfigured(): void {
    if (this.roomHandle <= 0 || this.state.localIdentity.trim().length === 0) {
      return;
    }
    const activeHost: string =
      this.trustedHostIdentity.length > 0 ? this.trustedHostIdentity : this.state.hostIdentity;
    const localIsHost: boolean =
      this.state.localRole === ParticipantRole.HOST ||
      (activeHost.length > 0 && activeHost === this.state.localIdentity);
    const localIsCohost: boolean = this.state.localRole === ParticipantRole.CO_HOST;
    const sid: string = this.activeRoomSid.trim();

    if (!this.danmakuPollController.isConfigured() || (sid.length > 0 && this.configuredDanmakuPollSid !== sid)) {
      const ok: boolean = this.danmakuPollController.configure(
        this.roomHandle,
        this.state.localIdentity,
        this.findLocalDisplayName(),
        activeHost,
        localIsHost,
        localIsCohost,
        sid,
        true
      );
      if (ok) {
        this.configuredDanmakuPollSid = sid;
      }
    } else if (activeHost.length > 0) {
      this.danmakuPollController.setAuthority(activeHost, localIsCohost, this.state.localIdentity);
    }
  }

  private resolveRemoteControlPeerStamp(peerIdentity: string): RemoteControlPeerStamp | null {
    const cleanId: string = peerIdentity.trim();
    if (cleanId.length === 0 || cleanId === this.state.localIdentity) {
      return null;
    }
    let found: boolean = false;
    for (let i: number = 0; i < this.state.participants.length; i++) {
      const p: ParticipantUiState = this.state.participants[i];
      if (!p.isLocal && p.identity === cleanId) {
        found = true;
        break;
      }
    }
    if (!found) {
      return null;
    }
    const key = this.makeParticipantKey(cleanId);
    if (key === null) return null;
    return {
      generation: key.nativeRoomGeneration,
      incarnation: key.incarnation
    };
  }

  private syncRemoteControlShareTarget(): void {
    if (this.remoteControlSession === null) {
      return;
    }
    const peerId: string | null =
      this.state.activeShareParticipantId.trim().length > 0 &&
      this.state.activeShareParticipantId !== this.state.localIdentity
        ? this.state.activeShareParticipantId
        : null;
    const trackSid: string | null =
      peerId !== null && this.state.activeShareTrackSid.trim().length > 0
        ? this.state.activeShareTrackSid
        : null;
    this.remoteControlSession.onRemoteShareTrackChanged(peerId, trackSid);
  }

  public getRemoteControlState(): RemoteControlSessionState {
    if (this.remoteControlSession !== null) {
      return this.remoteControlSession.currentState();
    }
    return createIdleRemoteControlState();
  }

  public getRemoteControlStatusNotice(): string {
    if (this.remoteControlSession !== null) {
      return this.remoteControlSession.currentStatusNotice();
    }
    return '';
  }

  public setRemoteControlViewVisible(visible: boolean): void {
    if (this.remoteControlViewVisible === visible) return;
    this.remoteControlViewVisible = visible;
    if (this.remoteControlSession !== null) {
      this.remoteControlSession.setViewVisible(visible && this.remoteControlForeground);
    }
  }

  public setRemoteControlForeground(foreground: boolean): void {
    if (this.remoteControlForeground === foreground) return;
    this.remoteControlForeground = foreground;
    this.remoteControlSession?.setViewVisible(foreground && this.remoteControlViewVisible);
    if (this.roomHandle > 0 && this.state.connected) {
      this.applyCurrentViewportMediaPlan();
    }
  }

  public requestRemoteControl(): boolean {
    const sharerId: string = this.state.activeShareParticipantId.trim();
    const trackSid: string = this.state.activeShareTrackSid.trim();
    if (
      this.roomHandle <= 0 ||
      this.remoteControlSession === null ||
      sharerId.length === 0 ||
      sharerId === this.state.localIdentity ||
      trackSid.length === 0
    ) {
      return false;
    }
    this.remoteControlSession.onRemoteShareTrackChanged(sharerId, trackSid);
    return this.remoteControlSession.requestControl(
      sharerId,
      this.resolveParticipantName(sharerId),
      trackSid
    );
  }

  public releaseRemoteControl(): void {
    if (this.remoteControlSession !== null) {
      this.remoteControlSession.stop();
    }
  }

  public sendRemoteControlTap(nx: number, ny: number, button: number = 1): boolean {
    return this.remoteControlSession !== null ? this.remoteControlSession.sendTap(nx, ny, button) : false;
  }

  public sendRemoteControlScroll(nx: number, ny: number, delta: number): boolean {
    return this.remoteControlSession !== null ? this.remoteControlSession.sendScroll(nx, ny, delta) : false;
  }

  public sendRemoteControlMove(nx: number, ny: number): boolean {
    return this.remoteControlSession !== null ? this.remoteControlSession.sendMove(nx, ny) : false;
  }

  public sendRemoteControlButton(nx: number, ny: number, button: number, down: boolean): boolean {
    return this.remoteControlSession !== null
      ? this.remoteControlSession.sendButton(nx, ny, button, down)
      : false;
  }

  public sendRemoteControlKey(code: number, down: boolean, extended: boolean = false): boolean {
    return this.remoteControlSession !== null
      ? this.remoteControlSession.sendKey(code, down, extended)
      : false;
  }

  public getRoomGeneration(): number {
    return this.currentRoomGeneration;
  }

  public addStateListener(listener: MeetingStateListener): void {
    if (this.stateListeners.indexOf(listener) < 0) {
      this.stateListeners.push(listener);
    }
  }

  public removeStateListener(listener: MeetingStateListener): void {
    const idx: number = this.stateListeners.indexOf(listener);
    if (idx >= 0) {
      this.stateListeners.splice(idx, 1);
    }
  }

  public addTranscriptListener(listener: TranscriptListener): () => void {
    if (this.transcriptListeners.indexOf(listener) < 0) {
      this.transcriptListeners.push(listener);
    }
    listener(this.transcriptAggregator.getSegments());
    return (): void => {
      this.removeTranscriptListener(listener);
    };
  }

  public removeTranscriptListener(listener: TranscriptListener): void {
    const idx: number = this.transcriptListeners.indexOf(listener);
    if (idx >= 0) {
      this.transcriptListeners.splice(idx, 1);
    }
  }

  private notifyTranscriptListeners(segments: Array<TranscriptSegment>): void {
    const snapshot: Array<TranscriptListener> = this.transcriptListeners.slice(0);
    for (let i: number = 0; i < snapshot.length; i++) {
      snapshot[i](segments);
    }
  }

  public addWhiteboardListener(listener: WhiteboardSceneListener): void {
    if (this.whiteboardListeners.indexOf(listener) < 0) {
      this.whiteboardListeners.push(listener);
    }
  }

  public removeWhiteboardListener(listener: WhiteboardSceneListener): void {
    const idx: number = this.whiteboardListeners.indexOf(listener);
    if (idx >= 0) {
      this.whiteboardListeners.splice(idx, 1);
    }
  }

  public addQosListener(listener: QosUpdateListener): void {
    if (this.qosListeners.indexOf(listener) < 0) {
      this.qosListeners.push(listener);
    }
  }

  public removeQosListener(listener: QosUpdateListener): void {
    const idx: number = this.qosListeners.indexOf(listener);
    if (idx >= 0) {
      this.qosListeners.splice(idx, 1);
    }
  }

  public addAudioLevelListener(listener: AudioLevelListener): void {
    if (this.audioLevelListeners.indexOf(listener) < 0) {
      this.audioLevelListeners.push(listener);
    }
  }

  public removeAudioLevelListener(listener: AudioLevelListener): void {
    const idx: number = this.audioLevelListeners.indexOf(listener);
    if (idx >= 0) {
      this.audioLevelListeners.splice(idx, 1);
    }
  }

  private notifyAudioLevel(identity: string, audioLevel: number, isSpeaking: boolean): void {
    for (let i: number = 0; i < this.audioLevelListeners.length; i++) {
      this.audioLevelListeners[i](identity, audioLevel, isSpeaking);
    }
  }

  public setViewportSyncListener(listener: ViewportSyncListener | null): void {
    this.viewportSyncListener = listener;
  }

  public requestViewportSync(page: number, pageSize: number, layoutMode: string): boolean {
    if (this.viewportSyncListener === null) {
      return false;
    }
    this.viewportSyncListener(page, pageSize, layoutMode);
    return true;
  }

  private cleanupCancelledJoinControllers(gen: number): void {
    if (this.controllerGeneration === gen && this.roomHandle <= 0 && this.state.meetingId.length === 0) {
      this.audioRouteController.stop();
      this.audioFocusController.stop();
      this.networkMonitor.stop();
    }
  }

  public async joinMeeting(params: MeetingJoinParams): Promise<boolean> {
    const retiring = this.leaveMeeting('rejoin');
    const retired: number = this.currentRoomGeneration;
    await retiring;
    if (retired !== this.currentRoomGeneration) return false;
    this.currentRoomGeneration += 1;
    const gen: number = this.currentRoomGeneration;
    this.meetingStartedAtMs = Date.now();
    this.lastRecordingPath = '';
    KernelNativeBridge.ensureRuntimeInitialized();
    const e2eeAvail: boolean = KernelNativeBridge.e2eeBackendAvailable();
    if (params.e2eeEnabled && (!e2eeAvail || params.e2eePassphrase.trim().length === 0)) {
      throw new Error(AppStrings.get('error_encrypted_join'));
    }
    try {
      const startup = this.tasks.startup.begin(gen);
      this.armStartupTimeout(gen);
      this.submitRoomConnection(params, gen, e2eeAvail).then((submitted: boolean): void => {
        if (!submitted) startup.finish(false);
      }).catch((err: Error): void => { startup.finish(false, err); });
      const committed: boolean = await startup.result;
      if (gen !== this.currentRoomGeneration) return false;
      if (!committed) await this.leaveMeeting('join_failed');
      return committed;
    } catch (err) {
      if (gen !== this.currentRoomGeneration) return false;
      await this.leaveMeeting('join_failed');
      throw err as Error;
    }
  }

  private armStartupTimeout(gen: number): void {
    this.tasks.startup.arm(gen, ROOM_CONNECT_TIMEOUT_MS, () => this.failRoomStartup(gen), 'Room startup timed out');
  }

  private failRoomStartup(gen: number): void {
    if (gen !== this.currentRoomGeneration) return;
    try {
      if (this.nativeRoomConnectGen === 0) this.lifecycleDriver?.onConnectFailed(gen);
      else this.lifecycleDriver?.onDisconnected(gen);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'roomStartupFailure', err as Object);
    }
  }

  private retireInterruptedCamera(camera: OhosCameraCapturer, room: number): void {
    if (camera !== this.cameraCapturer || room !== this.roomHandle) return;
    this.detachLocalCameraEffectsSource();
    this.trackMediaOperation(true, camera.stopCapture(room), 'retireInterruptedCamera');
  }

  private recoveryMedia(driver: NativeMediaIntentDriver): RecoveryMedia {
    const room = this.roomHandle;
    const camera = this.cameraCapturer;
    return {
      generation: this.currentRoomGeneration, room: room, driver: driver, state: this.state,
      audioSource: this.audioSourceHandle, micCapture: this.micCaptureHandle, micSid: this.micTrackSid,
      camera: camera,
      retireMic: (): void => this.stopMicrophonePublish(room),
      retireCamera: (): void => this.retireInterruptedCamera(camera, room)
    };
  }

  private suspendLocalMedia(gen: number): void {
    const driver = this.mediaIntentDriver;
    if (driver === null) return;
    this.micRequestRevision += 1;
    this.micToggleChain = null;
    this.camToggleChain = null;
    const audioConfirmed = this.state.micEnabled;
    const videoConfirmed = this.state.cameraEnabled && this.cameraCapturer.isActive();
    this.mediaRecovery = new MeetingMediaRecovery(this.recoveryMedia(driver));
    // A still-pending initial application is no longer operational. Core may
    // commit a degraded startup, but the join must wait for transport recovery.
    this.tasks.initialAudio.pending(gen)?.finish(audioConfirmed);
    this.tasks.initialVideo.pending(gen)?.finish(videoConfirmed);
    this.audioFocusController.notifyMuteHint(true);
    this.updateLocalAudioLevelFromNative();
    this.updateLocalParticipantFlags();
  }

  private consumeLifecycle(gen: number, transition: SessionLifecycleTransitionSummary): void {
    if (gen !== this.currentRoomGeneration || !transition.accepted || !transition.startupTerminal) return;
    if (!transition.startupCommitted) {
      this.tasks.startup.pending(gen)?.finish(false);
      return;
    }
    if (transition.reconnectPending || !transition.operationalReady) return;
    const recovery = this.mediaRecovery;
    this.mediaRecovery = null;
    if (recovery !== null && this.mediaIntentDriver !== null) {
      const restore = recovery.resume(this.recoveryMedia(this.mediaIntentDriver), transition);
      if (restore.microphone) {
        this.observeMediaApplication(gen, false, false, this.applyMicrophoneIntent(true, true, 'reconnect'));
      }
      if (restore.camera) {
        this.observeMediaApplication(gen, false, true, this.applyCameraIntent(true, false, 'reconnect'));
      }
      this.updateLocalParticipantFlags();
    }
    this.tasks.startup.pending(gen)?.finish(true);
  }

  private async submitRoomConnection(params: MeetingJoinParams, gen: number, e2eeAvail: boolean): Promise<boolean> {
    this.nativeRoomConnectGen = 0;
    const driver = new NativeSessionLifecycleDriver();
    this.lifecycleDriver = driver;
    const started = driver.beginSession({
      sessionGeneration: gen,
      startupMode: STARTUP_MODE_PER_TRACK_INDEPENDENT,
      reconnectPolicy: RECONNECT_POLICY_PRESERVE_INTENT,
      audioRequirement: params.initialMicOn ? TRACK_REQ_OPTIONAL : TRACK_REQ_NOT_REQUESTED,
      videoRequirement: params.initialCameraOn ? TRACK_REQ_OPTIONAL : TRACK_REQ_NOT_REQUESTED,
      encryptionRequired: params.e2eeEnabled
    });
    if (!started.accepted) throw new Error('Session startup rejected');
    const intentDriver = new NativeMediaIntentDriver();
    this.mediaIntentDriver = intentDriver;
    const media = intentDriver.beginSession(
      gen, RECONNECT_POLICY_PRESERVE_INTENT, params.initialMicOn, params.initialCameraOn,
      this.settings.preferFrontCamera ? 'front' : 'back'
    );
    if (media.status !== 0 || !media.accepted) throw new Error('Media intent startup rejected');

    this.controllerGeneration = gen;
    this.networkMonitor.start();
    await this.audioFocusController.start({
      onPlayoutPaused: (paused: boolean) => {
        if (gen !== this.currentRoomGeneration) return;
        this.localPlayPausedByFocus = paused;
        if (this.roomHandle > 0) {
          this.audioRouteController.setAudioOutputMuted(
            this.roomHandle,
            paused || this.localOutputDeafened
          );
        }
      },
      onCaptureInterrupted: (interrupted: boolean) => this.handleCaptureInterruption(gen, interrupted),
      onDuckChanged: (_ducked: boolean) => {}
    });
    if (gen !== this.currentRoomGeneration) {
      this.cleanupCancelledJoinControllers(gen);
      return false;
    }
    await this.audioRouteController.start(this.settings.speakerDefaultOn);
    if (gen !== this.currentRoomGeneration) {
      this.cleanupCancelledJoinControllers(gen);
      return false;
    }

    this.whiteboardViewportActive = false;

    this.state = {
      meetingId: params.meetingId,
      meetingNumber: params.meetingNumber,
      title: params.title,
      connected: false,
      reconnecting: false,
      reconnectAttempt: 0,
      localIdentity: params.localIdentity,
      localRole: params.localIdentity === params.hostIdentity
        ? ParticipantRole.HOST
        : ParticipantRole.ATTENDEE,
      hostIdentity: params.hostIdentity,
      micEnabled: false,
      cameraEnabled: false,
      screenShareEnabled: false,
      screenSharePaused: false,
      screenShareCapturedContentVisible: true,
      canParticipantsShareScreen: true,
      speakerEnabled: this.settings.speakerDefaultOn,
      frontCamera: this.settings.preferFrontCamera,
      handRaised: false,
      allMutedByHost: false,
      e2eeEnabled: false,
      e2eeBackendAvailable: e2eeAvail,
      e2eeStatusText: params.e2eeEnabled ? 'OK' : '',
      e2eeRecoveryNeeded: false,
      activeShareParticipantId: '',
      activeShareTrackSid: '',
      pinnedParticipantId: '',
      spotlightParticipantId: '',
      waitingRoomCount: 0,
      participants: [
        {
          identity: params.localIdentity,
          displayName: params.localName.length > 0 ? params.localName : params.localIdentity,
          faceUrl: '',
          role: params.localIdentity === params.hostIdentity
            ? ParticipantRole.HOST
            : ParticipantRole.ATTENDEE,
          isLocal: true,
          isSpeaking: false,
          audioLevel: 0,
          micMuted: true,
          cameraEnabled: false,
          cameraTrackSid: '',
          screenShareEnabled: false,
          screenShareTrackSid: '',
          handRaised: false,
          quality: TileQuality.GOOD,
          joinedAtMs: Date.now(),
          isSip: false
        }
      ],
      chatMessages: [],
      transcripts: [],
      captionSettings: this.state.captionSettings,
      recordingStatus: this.recorder.getStatus(),
      errorBanner: ''
    };
    this.markChatMutated();
    this.notifyState();

    if (gen !== this.currentRoomGeneration) return false;
    try {
      const callbacks: NativeRoomCallbacks = this.buildRoomCallbacks(params, gen);
      const room: number = KernelNativeBridge.roomCreate(callbacks);
      this.roomHandle = room;
      this.syncRemoteAudioPcmDemand();
      this.remoteControlViewVisible = false;
      this.remoteControlSession = new NativeRemoteControlSession(room, {
        peerStamp: (peerIdentity: string): RemoteControlPeerStamp | null => {
          return this.resolveRemoteControlPeerStamp(peerIdentity);
        },
        displayName: (peerIdentity: string): string => {
          return this.resolveParticipantName(peerIdentity);
        },
        isViewVisible: (): boolean => {
          return this.remoteControlViewVisible && this.remoteControlForeground;
        },
        onStateChanged: (_rcState: RemoteControlSessionState, _notice: string | null): void => {
          if (gen !== this.currentRoomGeneration) return;
          this.notifyState();
        }
      });
      this.chatTransferSession = this.createTransfers(gen, room);
      if (this.chatTextDedupHandle > 0) {
        try {
          BusinessNativeBridge.chatTextDedupDestroy(this.chatTextDedupHandle);
        } catch (err) {
          CohavoraLogger.warn(LOG_TAG, 'chatTextDedupDestroyBeforeJoin', err as Object);
        }
      }
      this.chatTextDedupHandle = BusinessNativeBridge.chatTextDedupCreate();
      this.chatCoordinatorSessionCounter += 1;
      this.chatDisplayOrderCounter = 0;
      this.chatRemoteUiCounter = 0;
      this.chatEncryptionRevision = 0;
      this.lastE2eeKeyEpoch = -1;
      this.chatSeq = 0;
      this.roster.clear();
      this.trustedHostIdentity = params.hostIdentity.trim();
      this.currentCoHostIdentities = [];
      this.configuredWbAuthority = '';
      this.configuredDanmakuPollSid = '';
      this.activeRoomSid = '';
      this.lastParsedWbSnapshotJson = '';
      this.lastParsedWbScene = null;

      if (params.e2eeEnabled) {
        const keyBytes: Uint8Array = this.encoder.encodeInto(params.e2eePassphrase);
        const keyBuf: ArrayBuffer = this.toArrayBuffer(keyBytes);
        try {
          KernelNativeBridge.roomE2eeSetSharedKey(room, keyBuf, 0);
        } finally {
          keyBytes.fill(0);
          new Uint8Array(keyBuf).fill(0);
        }
        KernelNativeBridge.roomE2eeSetEnabled(room, true);
        this.state.e2eeEnabled = KernelNativeBridge.roomE2eeGetStatus(room).enabled;
        if (!this.state.e2eeEnabled) throw new Error(AppStrings.get('error_encrypted_join'));
      }
      this.ensureMediaEffectsRuntimeBound();

      const initialBudget: DeviceMediaBudgetConfig = this.resolveDeviceMediaBudget();
      this.viewportPageSize = initialBudget.defaultGridPageSize;
      this.viewportMaxTiles = initialBudget.defaultGridPageSize;

      this.syncVideoPublisherFrameMetadataFlags();

      const connectOpts: NativeConnectOptions = {
        url: params.livekitUrl,
        token: params.livekitToken,
        autoSubscribe: false,
        adaptiveStream: true,
        dynacast: true,
        connectTimeoutMs: ROOM_CONNECT_TIMEOUT_MS,
        enablePacketTrailer: this.frameTraceEnablePacketTrailer,
        videoBudget: initialBudget.videoBudget,
        defaultGridPageSize: initialBudget.defaultGridPageSize,
        sidebarLimit: initialBudget.sidebarLimit
      };
      this.armStartupTimeout(gen);
      KernelNativeBridge.roomConnectAsync(room, connectOpts);
      if (gen !== this.currentRoomGeneration) return false;
      this.startQosPolling();
      return true;
    } catch (err) {
      this.failRoomStartup(gen);
      throw err as Error;
    }
  }

  public async leaveMeeting(reason: string = 'user_left'): Promise<void> {
    // Every leave invalidates joins already waiting on the same teardown. Only
    // its first caller owns the resources and the generation passed to core.
    const retiring: number = this.currentRoomGeneration;
    this.currentRoomGeneration += 1;
    this.mediaRecovery = null;
    this.micToggleChain = null;
    this.camToggleChain = null;
    return this.tasks.retire(() => this.leaveCurrentRoom(reason, retiring));
  }

  private async leaveCurrentRoom(_reason: string, retiring: number): Promise<void> {
    const cleanup = new MeetingRetirement();
    const room = this.roomHandle;
    const camera = this.cameraCapturer;
    const lifecycle = this.lifecycleDriver;
    const intent = this.mediaIntentDriver;
    const dedup = this.chatTextDedupHandle;
    const transfer = this.chatTransferSession;
    const wb = this.whiteboardHandle;
    const remoteControl = this.remoteControlSession;
    this.roomHandle = 0;
    this.chatTextDedupHandle = 0;
    this.chatTransferSession = null;
    this.roster.clear();
    this.whiteboardHandle = 0;
    this.remoteControlSession = null;
    this.lifecycleDriver = null;
    this.mediaIntentDriver = null;
    if (lifecycle !== null) {
      cleanup.release('cancel', () => { lifecycle.onCancelOrLeave(retiring); });
    }
    const transcriptHook = this.preLeaveTranscriptHook;
    if (transcriptHook !== null && this.state.meetingId.length > 0 &&
      (this.state.transcripts.length > 0 || this.state.chatMessages.length > 0)) {
      cleanup.release('transcript', () => transcriptHook(cloneMeetingUiState(this.state)));
    }
    this.autoCaptionTriggeredForJoin = false;
    this.meetingStartedAtMs = 0;
    cleanup.release('recordingStatus', () => {
      const path: string = this.recorder.getStatus().outputPath;
      if (path.length > 0) this.lastRecordingPath = path;
    });
    this.viewportVisibleIdentities = [];
    this.viewportStageMeasured = false;
    this.state.connected = false;
    this.state.micEnabled = false;
    this.state.cameraEnabled = false;
    cleanup.release('qosPolling', () => this.stopQosPolling());
    cleanup.release('outboundPump', () => this.stopOutboundPump());
    cleanup.release('microphone', () => this.stopMicrophonePublish(room));
    this.captionRequestSeq += 1;
    cleanup.release('offlineSpeech', () => this.offlineSpeech.stop());
    this.localOutputDeafened = false;
    this.localPlayPausedByFocus = false;
    cleanup.release('remoteAudio', () => this.syncRemoteAudioPcmDemand(room));
    cleanup.release('captions', () => this.captionAgentController.stop());
    cleanup.release('translation', () => this.standaloneTranslationQueue.stop());
    this.speechMode = MeetingSpeechMode.OFF;
    this.speechStatusText = '';
    cleanup.release('recorder', () => this.recorder.stop());
    cleanup.release('cameraEffects', () => this.detachLocalCameraEffectsSource());
    await Promise.all([
      cleanup.releaseAsync('screenShare', async (): Promise<void> => { await this.screenShareManager.stopScreenShare(room); }),
      cleanup.releaseAsync('speech', () => this.speechEngine.stop()),
      cleanup.releaseAsync('preview', () => this.stopAllSettingsCameraPreviews()),
      cleanup.releaseAsync('camera', () => camera.stopCapture(room, true))
    ]);
    // A retired publisher can still invoke stopCapture internally on late failure.
    if (room > 0) cleanup.release('cameraOwner', () => {
      this.cameraCapturer = new OhosCameraCapturer(this.context);
    });
    cleanup.release('danmaku', () => this.danmakuPollController.retire());
    cleanup.release('effects', () => this.mediaEffectsController.retire());
    this.configuredDanmakuPollSid = '';

    if (dedup > 0) {
      cleanup.release('chatClear', () => BusinessNativeBridge.chatTextDedupClear(dedup));
      cleanup.release('chatDestroy', () => BusinessNativeBridge.chatTextDedupDestroy(dedup));
    }
    this.chatDisplayOrderCounter = 0;
    this.chatRemoteUiCounter = 0;
    this.chatEncryptionRevision = 0;
    this.lastE2eeKeyEpoch = -1;
    if (transfer !== null) cleanup.release('chatTransfer', () => transfer.destroy());

    cleanup.release('roomSync', () => this.clearBurstRoomSync());
    if (wb > 0) cleanup.release('whiteboard', () => KernelNativeBridge.whiteboardDestroy(wb));
    if (remoteControl !== null) cleanup.release('remoteControl', () => remoteControl.close());

    this.lastAppliedViewportPlanKey = '';
    if (room > 0) {
      cleanup.release('roomKey', () => KernelNativeBridge.roomE2eeZeroSharedKey(room));
      cleanup.release('roomDisconnect', () => KernelNativeBridge.roomDisconnect(room));
      cleanup.release('roomDestroy', () => KernelNativeBridge.roomDestroy(room));
    }
    this.state.e2eeStatusText = '';
    this.state.e2eeRecoveryNeeded = false;
    if (lifecycle !== null) {
      cleanup.release('completeTeardown', () => { lifecycle.completeTeardown(retiring); });
      cleanup.release('lifecycle', () => lifecycle.close());
    }
    if (intent !== null) {
      cleanup.release('endSession', () => { intent.endSession(retiring); });
      cleanup.release('mediaIntent', () => intent.close());
    }
    this.whiteboardViewportActive = false;
    cleanup.release('audioFocus', () => this.audioFocusController.stop());
    cleanup.release('audioRoute', () => this.audioRouteController.stop());
    cleanup.release('network', () => this.networkMonitor.stop());
    cleanup.release('annotation', () => this.annotationBus.reset());
    cleanup.release('transcripts', () => this.transcriptAggregator.clear());
    cleanup.release('qos', () => this.qosTracker.reset());
    this.lastParsedWbSnapshotJson = '';
    this.lastParsedWbScene = null;
    this.whiteboardScene = createEmptyWhiteboardScene();
    if (this.whiteboardEditTarget) {
      cleanup.release('notifyWhiteboard', () => this.notifyWhiteboard());
    }
    this.trustedHostIdentity = '';
    this.currentCoHostIdentities = [];
    this.configuredWbAuthority = '';
    this.activeRoomSid = '';
    this.state = createInitialMeetingUiState();
    this.markChatMutated();
    cleanup.release('notify', () => this.notifyState());
    if (cleanup.failed.length > 0) CohavoraLogger.warn(LOG_TAG, 'leaveCurrentRoom', cleanup.failed.join(','));
  }

  private handleCaptureInterruption(gen: number, interrupted: boolean): void {
    if (gen !== this.currentRoomGeneration) return;
    const driver = this.mediaIntentDriver;
    const capture = this.micCaptureHandle;
    if (interrupted && capture > 0) {
      try {
        KernelNativeBridge.micCaptureSetMuted(capture, true);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'micCaptureMuteOnInterrupt', err as Object);
        this.stopMicrophonePublish();
      }
    }
    if (driver === null) return;
    try {
      const tr = interrupted ? driver.onSystemInterrupt(gen, MEDIA_INTERRUPT_AUDIO_FOCUS_TRANSIENT, false) :
        driver.onSystemResume(gen, MEDIA_INTERRUPT_AUDIO_FOCUS_TRANSIENT);
      if (tr.status !== 0 || !tr.accepted) return;
      const snapshot = driver.snapshotV2();
      if (gen !== this.currentRoomGeneration || snapshot.sessionGeneration !== BigInt(gen)) return;
      if (!interrupted) {
        // OnSystemResume consumes the permission and emits a one-shot resume action.
        if ((tr.actions & MEDIA_ACTION_RESUME_MIC) === 0 || !snapshot.micDesired || !snapshot.micEffective ||
          !this.state.connected || this.roomHandle <= 0) return;
        if (!this.state.micEnabled || capture <= 0) {
          // The interrupted unmute may already have retired its pending source.
          this.applyMicrophoneIntent(true, true, 'restore').catch((err: Object) => {
            CohavoraLogger.warn(LOG_TAG, 'restoreMicrophoneAfterFocus', err);
          });
          return;
        }
      }
      if (capture <= 0 || capture !== this.micCaptureHandle || !KernelNativeBridge.micCaptureIsRunning(capture) ||
        !this.isCurrentMediaRevision(gen, false, snapshot.micMuteRevision, !interrupted)) return;
      if (!interrupted) KernelNativeBridge.micCaptureSetMuted(capture, false);
      this.confirmMediaApplied(gen, false, snapshot.micMuteRevision, !interrupted);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'mediaIntentInterrupt', err as Object);
    }
  }

  private trackMediaOperation(video: boolean, task: Promise<void>, label: string): void {
    const owner = task.catch((err: Object): void => {
      CohavoraLogger.warn(LOG_TAG, label, err);
    });
    if (video) this.camToggleChain = owner;
    else this.micToggleChain = owner;
    owner.then((): void => {
      // A cancelled operation can settle after its replacement has started.
      if (video && this.camToggleChain === owner) this.camToggleChain = null;
      if (!video && this.micToggleChain === owner) this.micToggleChain = null;
    });
  }

  private toggleRequestsOpen(video: boolean, desired: boolean, effective: boolean): boolean {
    if (!desired) return true;
    // A failed restoration can preserve the requested state without a live
    // device. Retry on the first click, but keep a click during recovery,
    // interruption or an outstanding open as a cancellation.
    const enabled = video ? this.state.cameraEnabled : this.state.micEnabled;
    const pending = video ? this.camToggleChain : this.micToggleChain;
    return effective && !enabled && pending === null && this.state.connected &&
      !this.state.reconnecting && this.mediaRecovery === null;
  }

  public async toggleMicrophone(micPermissionGranted: boolean = true, closeOnly: boolean = false): Promise<MediaIntentOutcome> {
    let open: boolean = !closeOnly && !this.state.micEnabled;
    if (!closeOnly && this.mediaIntentDriver !== null) {
      try {
        const snapshot = this.mediaIntentDriver.snapshot();
        open = this.toggleRequestsOpen(false, snapshot.micDesired, snapshot.micEffective);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'micIntentSnapshot', err as Object);
        return this.setMicrophoneEnabled(false);
      }
    }
    return this.setMicrophoneEnabled(open, micPermissionGranted);
  }

  public setMicrophoneEnabled(enabled: boolean, permissionGranted: boolean = true): Promise<MediaIntentOutcome> {
    return this.applyMicrophoneIntent(enabled, permissionGranted, 'user');
  }

  public startMicrophoneAfterAdmission(): Promise<MediaIntentOutcome> {
    return this.applyMicrophoneIntent(true, true, 'admission');
  }

  private markMediaPreparation(gen: number, video: boolean, preparing: boolean): void {
    const driver = this.mediaIntentDriver;
    if (driver === null || gen !== this.currentRoomGeneration) throw new Error('Media session retired');
    const result = driver.markPrepState(BigInt(gen), video,
      preparing ? MediaPrepState.ATTEMPTED : MediaPrepState.SKIPPED_BY_INTENT);
    if (result.status !== 0 || !result.accepted) throw new Error('Media preparation rejected');
  }

  private isCurrentMediaRevision(gen: number, video: boolean, revision: bigint, enabled: boolean): boolean {
    if (gen !== this.currentRoomGeneration || this.mediaIntentDriver === null) return false;
    const snapshot = this.mediaIntentDriver.snapshotV2();
    return snapshot.sessionGeneration === BigInt(gen) &&
      (video ? snapshot.camMuteRevision === revision && snapshot.camEffective === enabled :
        snapshot.micMuteRevision === revision && snapshot.micEffective === enabled);
  }

  private confirmMediaApplied(gen: number, video: boolean, revision: bigint, enabled: boolean): void {
    if (this.mediaIntentDriver === null || !this.isCurrentMediaRevision(gen, video, revision, enabled)) {
      throw new Error('Media completion superseded');
    }
    const result = this.mediaIntentDriver.onMuteApplied(BigInt(gen), video, revision);
    if (result.status !== 0 || !result.accepted) throw new Error('Media completion rejected');
  }

  private async applyMicrophoneIntent(
    enabled: boolean, permissionGranted: boolean, source: 'user' | 'admission' | 'restore' | 'reconnect'
  ): Promise<MediaIntentOutcome> {
    const gen: number = this.currentRoomGeneration;
    const room: number = this.roomHandle;
    const revision: number = ++this.micRequestRevision;
    const current = (): boolean => gen === this.currentRoomGeneration && room === this.roomHandle &&
      revision === this.micRequestRevision;
    const result: MediaIntentOutcome = {
      allowed: false, effectiveValue: this.state.micEnabled, reasonCode: 0,
      reasonMessage: '', requiresPermissionPrompt: false
    };
    if (enabled && (!this.state.connected || room <= 0)) return result;

    // Submit intent before waiting on the previous native operation. A release must
    // revoke even a press which has not yet finished publishing.
    let activate: boolean = enabled;
    let accepted: boolean = true;
    let muteRevision: bigint = BigInt(0);
    try {
      // A muted channel join may request its initial mic only after CONNECTED.
      // Never clear a focus interruption as though the user had just unmuted.
      if (source === 'admission' && (this.mediaIntentDriver === null ||
        (this.mediaIntentDriver.snapshot().activeInterrupts &
          (MEDIA_INTERRUPT_AUDIO_FOCUS_TRANSIENT | MEDIA_INTERRUPT_AUDIO_FOCUS_PERMANENT)) !== 0)) {
        return result;
      }
      if (this.mediaIntentDriver === null) throw new Error('Media session unavailable');
      if (!permissionGranted) {
        const outcome = NativeMediaIntentDriver.evaluate(
          MediaIntentAction.TOGGLE_MICROPHONE, enabled, permissionGranted, true,
          this.state.connected, this.state.activeShareParticipantId, this.state.localIdentity
        );
        accepted = outcome.allowed;
        activate = accepted && outcome.effectiveValue;
        if (!accepted) {
          this.state.errorBanner = outcome.reasonMessage;
          result.reasonCode = outcome.reasonCode;
          result.reasonMessage = outcome.reasonMessage;
          result.requiresPermissionPrompt = outcome.requiresPermissionPrompt;
          if (!permissionGranted) this.mediaIntentDriver?.onPermissionDenied(gen, false);
        }
      } else if (source === 'restore' || source === 'reconnect') {
        // Replaying a user unmute at startup or reconnect would clear an
        // outstanding focus interruption in the session's media policy.
        activate = enabled && this.mediaIntentDriver.snapshot().micEffective;
      } else {
        const transition = this.mediaIntentDriver.setUserMicDesired(gen, enabled);
        accepted = transition.status === 0 && transition.accepted;
        activate = enabled && accepted && transition.snapshot.micEffective;
      }
      const snapshot = this.mediaIntentDriver.snapshotV2();
      if (snapshot.sessionGeneration !== BigInt(gen)) throw new Error('Microphone session retired');
      muteRevision = snapshot.micMuteRevision;
      activate = activate && snapshot.micEffective;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'micIntent', err as Object);
      accepted = false;
      activate = false;
    }
    if (!activate && this.micCaptureHandle > 0) {
      try {
        KernelNativeBridge.micCaptureSetMuted(this.micCaptureHandle, true);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'micMuteCapture', err as Object);
        accepted = false;
        this.stopMicrophonePublish();
      }
    }
    if (!activate && !this.state.micEnabled) {
      // A pending publish or unmute can finish arbitrarily late. Cancel its
      // source now, so neither this close nor a new press waits for it.
      if (this.audioSourceHandle > 0) this.stopMicrophonePublish();
      this.micToggleChain = null;
      this.tasks.initialAudio.pending(gen)?.finish(false);
    }

    const nextRun = (this.micToggleChain ?? Promise.resolve()).then(async (): Promise<void> => {
      if (!current()) return;
      try {
        if (activate) {
          if (!this.isCurrentMediaRevision(gen, false, muteRevision, true)) return;
          this.markMediaPreparation(gen, false, true);
          if (this.micTrackSid.length > 0) {
            this.micTrackSid = KernelNativeBridge.roomResolveLocalTrackSid(room, this.micTrackSid, this.audioSourceHandle);
          }
          // A prior superseded publish may have failed before assigning a SID.
          if (this.micTrackSid.length === 0 && this.audioSourceHandle > 0) this.stopMicrophonePublish();
          // Retry once when the server has retired the previously published SID.
          for (let attempt: number = 0; attempt < 2; attempt++) {
            await this.ensureMicPublished();
            if (!current()) return;
            if (!this.state.connected || this.micTrackSid.length === 0 || this.micCaptureHandle <= 0 ||
              !this.isCurrentMediaRevision(gen, false, muteRevision, true)) {
              throw new Error('Microphone publish not confirmed');
            }
            const status: number = await KernelNativeBridge.roomSetTrackMutedAsync(room, this.micTrackSid, false);
            if (!current()) return;
            if (status === 15 && attempt === 0) {
              this.micTrackSid = '';
              this.stopMicrophonePublish();
              continue;
            }
            if (status !== 0 || !this.state.connected || this.micCaptureHandle <= 0 ||
              !KernelNativeBridge.micCaptureIsRunning(this.micCaptureHandle) ||
              !this.isCurrentMediaRevision(gen, false, muteRevision, true)) {
              throw new Error('Microphone unmute not confirmed');
            }
            KernelNativeBridge.micCaptureSetMuted(this.micCaptureHandle, false);
            break;
          }
        } else if (room > 0 && this.micTrackSid.length > 0) {
          const status: number = await KernelNativeBridge.roomSetTrackMutedAsync(room, this.micTrackSid, true);
          if (!current()) return;
          if (status !== 0) throw new Error('Microphone mute not confirmed');
        }
        if (accepted) this.confirmMediaApplied(gen, false, muteRevision, activate);
        result.allowed = accepted && enabled === activate;
        result.effectiveValue = activate;
      } catch (err) {
        if (!current()) return;
        CohavoraLogger.warn(LOG_TAG, 'applyMicIntent', err as Object);
        this.stopMicrophonePublish();
        result.effectiveValue = false;
        if (activate) {
          try {
            if (source !== 'reconnect' && this.isCurrentMediaRevision(gen, false, muteRevision, true)) {
              this.mediaIntentDriver?.setUserMicDesired(gen, false);
            }
          } catch (resetErr) {
            CohavoraLogger.warn(LOG_TAG, 'resetMicIntent', resetErr as Object);
          }
          result.reasonCode = -1;
          result.reasonMessage = AppStrings.get('media_mic_publish_failed');
          this.state.errorBanner = result.reasonMessage;
        }
      }
      this.state.micEnabled = result.effectiveValue;
      this.audioFocusController.notifyMuteHint(!result.effectiveValue);
      if (!result.effectiveValue) this.updateLocalAudioLevelFromNative();
      this.updateLocalParticipantFlags();
      this.notifyState();
    });
    this.trackMediaOperation(false, nextRun, 'micToggleChain');
    await nextRun;
    return result;
  }

  public toggleCamera(cameraPermissionGranted: boolean = true, closeOnly: boolean = false): Promise<MediaIntentOutcome> {
    return this.applyCameraIntent(cameraPermissionGranted, closeOnly, 'user');
  }

  private async applyCameraIntent(
    permissionGranted: boolean, closeOnly: boolean, source: 'user' | 'startup' | 'reconnect'
  ): Promise<MediaIntentOutcome> {
    const restore: boolean = source !== 'user';
    const gen: number = this.currentRoomGeneration;
    const room: number = this.roomHandle;
    const camera = this.cameraCapturer;
    const driver = this.mediaIntentDriver;
    const current = (): boolean => gen === this.currentRoomGeneration && this.roomHandle === room &&
      camera === this.cameraCapturer && driver === this.mediaIntentDriver;
    const result: MediaIntentOutcome = {
      allowed: false, effectiveValue: this.state.cameraEnabled, reasonCode: 0,
      reasonMessage: '', requiresPermissionPrompt: false
    };
    if (driver === null || room <= 0) return result;
    const previous = driver.snapshotV2();
    if (previous.sessionGeneration !== BigInt(gen)) return result;
    const desired: boolean = restore ? previous.camEffective :
      !closeOnly && this.toggleRequestsOpen(true, previous.camDesired, previous.camEffective);
    if (restore && !desired) return result;
    const outcome: MediaIntentOutcome = NativeMediaIntentDriver.evaluate(
      MediaIntentAction.TOGGLE_CAMERA, desired, permissionGranted, !desired || camera.hasHardwareCamera(),
      this.state.connected, this.state.activeShareParticipantId, this.state.localIdentity
    );
    if (!outcome.allowed && desired) {
      if (!current() || !this.isCurrentMediaRevision(gen, true, previous.camMuteRevision, previous.camEffective)) {
        return result;
      }
      if (!permissionGranted) driver.onPermissionDenied(gen, true);
      else if (source === 'startup' && !this.state.cameraEnabled && previous.camDesired) driver.setUserCamDesired(gen, false);
      else if (source === 'reconnect') this.retireInterruptedCamera(camera, room);
      this.state.errorBanner = outcome.reasonMessage;
      this.notifyState();
      return outcome;
    }
    // Submit before joining the queue so a close invalidates an in-flight publish.
    if (!restore) {
      const transition = driver.setUserCamDesired(gen, desired, this.state.frontCamera ? 'front' : 'back');
      if (transition.status !== 0 || !transition.accepted) return result;
    }
    const snapshot = driver.snapshotV2();
    const revision: bigint = snapshot.camMuteRevision;
    const activate: boolean = desired && snapshot.camEffective;
    const applicable = (): boolean => current() && this.isCurrentMediaRevision(gen, true, revision, activate);
    const apply = async (): Promise<void> => {
      if (!applicable()) return;
      try {
        if (activate) {
          this.markMediaPreparation(gen, true, true);
          await this.stopAllSettingsCameraPreviews();
          if (!applicable() || !this.state.connected) return;
          const videoCodec: string = resolvePublishVideoCodec(
            this.settings.videoCodecPreference, this.settings.videoEncoderMode, this.state.e2eeEnabled
          );
          for (let attempt: number = 0; attempt < 2; attempt++) {
            if (!camera.isActive()) {
              await camera.startCaptureAndPublish(room, this.state.frontCamera, this.settings.videoQuality, videoCodec,
                (): boolean => applicable() && this.state.connected);
            }
            if (!applicable()) return;
            const sid: string = camera.getPublishedTrackSid();
            if (!this.state.connected || !camera.isActive() || sid.length === 0 ||
              sid.startsWith('pending_')) {
              throw new Error('Camera publish not confirmed');
            }
            const rc: number = await KernelNativeBridge.roomSetTrackMutedAsync(room, sid, false);
            if (!applicable()) return;
            if (!this.state.connected || !camera.isActive() || camera.getPublishedTrackSid() !== sid) {
              throw new Error('Camera unmute superseded');
            }
            if (rc === 15 && attempt === 0) {
              this.detachLocalCameraEffectsSource();
              camera.clearPublishedTrackSid();
              await camera.stopCapture(0);
              if (!applicable() || !this.state.connected) return;
              continue;
            }
            if (rc !== 0) throw new Error('Camera unmute not confirmed');
            break;
          }
          this.attachLocalCameraEffectsSource();
        } else {
          this.tasks.initialVideo.pending(gen)?.finish(false);
          this.detachLocalCameraEffectsSource();
          await camera.stopCapture(room);
          if (!applicable()) return;
          if (camera.isActive() || camera.getPublishedTrackSid().length !== 0) {
            throw new Error('Camera stop not confirmed');
          }
        }
        this.confirmMediaApplied(gen, true, revision, activate);
        result.allowed = desired === activate;
        result.effectiveValue = activate;
      } catch (err) {
        if (!applicable()) return;
        CohavoraLogger.warn(LOG_TAG, 'applyCameraIntent', err as Object);
        if (activate) {
          this.detachLocalCameraEffectsSource();
          await camera.stopCapture(room);
          if (!applicable()) return;
          if (source !== 'reconnect') driver.setUserCamDesired(gen, false);
        }
        result.effectiveValue = false;
        result.reasonCode = -1;
        result.reasonMessage = AppStrings.get('media_camera_publish_failed');
        this.state.errorBanner = result.reasonMessage;
      }
      this.state.cameraEnabled = result.effectiveValue;
      this.state.frontCamera = camera.isFrontCamera();
      this.updateLocalParticipantFlags();
      this.notifyState();
    };
    // A close revokes the previous revision immediately. Do not queue it behind
    // an unbounded publish/unmute ACK. Subsequent opens wait for this stop.
    const nextRun = activate ? (this.camToggleChain ?? Promise.resolve()).then(apply) : apply();
    this.trackMediaOperation(true, nextRun, 'camToggleChain');
    await nextRun;
    return result;
  }

  public async switchCamera(): Promise<void> {
    const driver = this.mediaIntentDriver;
    if (driver === null || !this.state.cameraEnabled || this.roomHandle <= 0) return;
    const gen: number = this.currentRoomGeneration;
    const room: number = this.roomHandle;
    const camera = this.cameraCapturer;
    const revision: bigint = driver.snapshotV2().camMuteRevision;
    const applicable = (): boolean => room === this.roomHandle && camera === this.cameraCapturer &&
      driver === this.mediaIntentDriver && this.isCurrentMediaRevision(gen, true, revision, true);
    const nextRun = (this.camToggleChain ?? Promise.resolve()).then(async (): Promise<void> => {
      if (!applicable() || !this.state.cameraEnabled) return;
      try {
        await camera.switchCamera(room, (): void => {
          if (applicable()) this.detachLocalCameraEffectsSource();
        }, applicable);
        if (!applicable()) return;
        if (!camera.isActive() || camera.getPublishedTrackSid().length === 0) {
          throw new Error('Camera switch fallback publish was not confirmed');
        }
        this.attachLocalCameraEffectsSource();
      } catch (err) {
        if (!applicable()) return;
        CohavoraLogger.warn(LOG_TAG, 'switchCamera', err as Object);
        this.detachLocalCameraEffectsSource();
        await camera.stopCapture(room);
        if (!applicable()) return;
        driver.setUserCamDesired(gen, false);
        this.state.cameraEnabled = false;
        this.state.errorBanner = AppStrings.get('media_camera_publish_failed');
      }
      this.state.frontCamera = camera.isFrontCamera();
      this.updateLocalParticipantFlags();
      this.notifyState();
    });
    this.trackMediaOperation(true, nextRun, 'switchCameraChain');
    await nextRun;
  }

  private syncLocalShareState(): void {
    // Rotation and system-audio changes can replace the publication without
    // going through the UI toggle. Keep the tile and annotation scope together.
    const sharing = this.screenShareManager.isSharing();
    const sid = sharing ? this.screenShareManager.getPublishedTrackSid() : '';
    this.state.screenShareEnabled = sharing && sid.length > 0;
    this.state.screenSharePaused = sharing && this.screenShareManager.isPaused();
    this.state.screenShareCapturedContentVisible = !sharing || this.screenShareManager.isCapturedContentVisible();
    if (this.state.screenShareEnabled) {
      if (this.state.activeShareParticipantId !== this.state.localIdentity || this.state.activeShareTrackSid !== sid) {
        this.state.activeShareParticipantId = this.state.localIdentity;
        this.state.activeShareTrackSid = sid;
        this.annotationBus.setActiveShareScope(this.state.localIdentity, sid);
      }
    } else if (this.state.activeShareParticipantId === this.state.localIdentity) {
      this.state.activeShareParticipantId = '';
      this.state.activeShareTrackSid = '';
      this.annotationBus.setActiveShareScope('', '');
    }
    this.updateLocalParticipantFlags();
  }

  public async toggleScreenShare(
    consentGranted: boolean = true,
    options: ScreenShareOptions = createDefaultScreenShareOptions()
  ): Promise<MediaIntentOutcome> {
    const generation: number = this.currentRoomGeneration;
    const desired: boolean = !this.state.screenShareEnabled;
    const outcome: MediaIntentOutcome = NativeMediaIntentDriver.evaluate(
      MediaIntentAction.TOGGLE_SCREEN_SHARE,
      desired,
      consentGranted,
      true,
      this.state.connected,
      this.state.activeShareParticipantId,
      this.state.localIdentity
    );
    if (!outcome.allowed) {
      this.state.errorBanner = outcome.reasonMessage;
      this.notifyState();
      return outcome;
    }

    if (outcome.effectiveValue && this.roomHandle > 0) {
      const room: number = this.roomHandle;
      if (this.screenShareManager.isStarting()) {
        outcome.allowed = false;
        outcome.effectiveValue = false;
        return outcome;
      }
      this.state.errorBanner = '';
      const rawRequestedCodec: string =
        options.videoCodec !== undefined && options.videoCodec.trim().length > 0
          ? options.videoCodec.trim().toLowerCase()
          : resolvePublishVideoCodec(
              this.settings.videoCodecPreference,
              this.settings.videoEncoderMode,
              this.state.e2eeEnabled
            );
      const resolvedCodec: string =
        this.state.e2eeEnabled && (rawRequestedCodec === 'h265' || rawRequestedCodec === 'av1')
          ? 'h264'
          : rawRequestedCodec;
      const effectiveShareOptions: ScreenShareOptions = {
        captureSystemAudio: options.captureSystemAudio,
        privacyModeEnabled: options.privacyModeEnabled,
        highClarityMode: options.highClarityMode,
        frameWidth: options.frameWidth,
        frameHeight: options.frameHeight,
        videoCodec: resolvedCodec
      };
      let sid: string = '';
      try {
        sid = await this.screenShareManager.startScreenShare(room, effectiveShareOptions);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'startScreenShare', err as Object);
      }
      if (generation !== this.currentRoomGeneration) {
        outcome.allowed = false;
        outcome.effectiveValue = false;
        return outcome;
      }
      if (room !== this.roomHandle || !sid || !this.screenShareManager.isSharing() ||
        sid !== this.screenShareManager.getPublishedTrackSid()) {
        outcome.allowed = false;
        outcome.effectiveValue = false;
        const reason: ScreenShareFailureReason = this.screenShareManager.getLastFailureReason();
        if (reason === ScreenShareFailureReason.EMULATOR_UNSUPPORTED) {
          outcome.reasonMessage = AppStrings.get('error_share_emulator_unsupported');
        } else if (reason === ScreenShareFailureReason.CANCELED) {
          outcome.reasonMessage = AppStrings.get('error_share_consent_canceled');
        } else if (reason === ScreenShareFailureReason.TIMEOUT) {
          outcome.reasonMessage = AppStrings.get('error_share_consent_timeout');
        } else {
          outcome.reasonMessage = AppStrings.get('error_share_capture');
        }
        if (room === this.roomHandle && !this.screenShareManager.isSharing() &&
          !this.screenShareManager.isStarting() && reason !== ScreenShareFailureReason.NONE) {
          this.state.errorBanner = outcome.reasonMessage;
          this.notifyState();
        }
        return outcome;
      }
      this.state.errorBanner = '';
    } else {
      this.screenShareManager.stopScreenShare(this.roomHandle);
      if (generation !== this.currentRoomGeneration) {
        outcome.allowed = false;
        return outcome;
      }
    }
    this.syncLocalShareState();
    this.notifyState();
    return outcome;
  }

  public async stopScreenShare(): Promise<void> {
    if (this.state.screenShareEnabled || this.screenShareManager.isSharing() || this.screenShareManager.isStarting()) {
      const gen = this.currentRoomGeneration;
      this.screenShareManager.stopScreenShare(this.roomHandle);
      if (gen !== this.currentRoomGeneration) return;
      this.syncLocalShareState();
      this.notifyState();
    }
  }

  public isScreenSharePaused(): boolean {
    return this.screenShareManager.isPaused();
  }

  public toggleScreenSharePaused(): boolean {
    if (!this.screenShareManager.isSharing()) {
      return false;
    }
    const nextPaused: boolean = !this.screenShareManager.isPaused();
    this.screenShareManager.setPaused(this.roomHandle, nextPaused);
    this.state.screenSharePaused = this.screenShareManager.isPaused();
    this.state.screenShareCapturedContentVisible = this.screenShareManager.isCapturedContentVisible();
    this.notifyState();
    return nextPaused;
  }

  public setShareSystemAudioEnabled(enabled: boolean): void {
    this.screenShareManager.setSystemAudioEnabled(enabled);
    this.notifyState();
  }

  public setShareHighClarityEnabled(highClarity: boolean): void {
    this.screenShareManager.setHighClarityMode(highClarity);
    this.notifyState();
  }

  public presentSharePicker(): boolean {
    return this.screenShareManager.presentPicker();
  }

  public setShareExcludeWindowIds(ids: Array<number>): void {
    this.screenShareManager.setExcludeWindowIds(ids);
  }

  public toggleSpeaker(): void {
    const next: boolean = !this.state.speakerEnabled;
    this.state.speakerEnabled = next;
    this.audioRouteController.setSpeakerphoneOn(next);
    this.notifyState();
  }

  public setViewportMediaPlan(plan: NativeViewportMediaPlan): void {
    if (this.roomHandle <= 0 || !this.state.connected) {
      return;
    }
    try {
      KernelNativeBridge.roomSetViewportMediaPlan(this.roomHandle, plan);
      this.lastAppliedViewportPlanKey = `${this.roomHandle}|${JSON.stringify(plan)}`;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'setViewportMediaPlan', err as Object);
    }
  }

  public pinParticipant(identity: string): void {
    const clean: string = identity.trim();
    this.state.pinnedParticipantId = this.state.pinnedParticipantId === clean ? '' : clean;
    this.applyCurrentViewportMediaPlan();
    this.notifyState();
  }

  public resolveDeviceMediaBudget(): DeviceMediaBudgetConfig {
    try {
      const disp: display.Display = display.getDefaultDisplaySync();
      const density: number = Math.max(1, disp.densityPixels);
      const dispWVp: number = Math.max(160, Math.round(disp.width / density));
      const dispHVp: number = Math.max(90, Math.round(disp.height / density));
      if (!this.viewportStageMeasured) {
        this.viewportStageWidthVp = dispWVp;
        this.viewportStageHeightVp = dispHVp;
      }
      const shortSideVp: number = Math.min(disp.width, disp.height) / density;
      this.viewportDevicePixelRatio = Math.max(1.0, Math.min(4.0, density));
      if (shortSideVp >= 600) {
        return { videoBudget: 9, defaultGridPageSize: 9, sidebarLimit: 4 };
      }
    } catch (_err) {
    }
    return { videoBudget: 4, defaultGridPageSize: 4, sidebarLimit: 3 };
  }

  private mapKernelLayoutMode(uiLayoutMode: number): number {
    if (uiLayoutMode === 0) return KernelVideoLayoutMode.GRID;
    if (uiLayoutMode === 1) return KernelVideoLayoutMode.SPEAKER;
    if (uiLayoutMode === 2) return KernelVideoLayoutMode.PIP;
    return KernelVideoLayoutMode.AUTO;
  }

  public updateViewportPlan(
    maxVisibleVideoTiles: number,
    preferredMaxWidth: number,
    preferredMaxHeight: number,
    pinnedIdentity: string,
    visibleIdentities: Array<string>,
    layoutMode: number = this.viewportLayoutMode,
    page: number = this.viewportPage,
    options?: ViewportPlanUpdateOptions
  ): void {
    this.viewportLayoutMode = Math.max(0, layoutMode);
    this.viewportPage = Math.max(0, page);
    this.viewportMaxTiles = Math.max(0, maxVisibleVideoTiles);
    this.viewportWidth = Math.max(160, preferredMaxWidth);
    this.viewportHeight = Math.max(120, preferredMaxHeight);
    this.state.pinnedParticipantId = pinnedIdentity;
    this.viewportVisibleIdentities = visibleIdentities.slice(0);
    if (options !== undefined) {
      if (options.pageSize !== undefined && options.pageSize > 0) {
        this.viewportPageSize = Math.max(1, Math.min(49, Math.floor(options.pageSize)));
      }
      if (options.stageWidthVp !== undefined && options.stageWidthVp > 0) {
        this.viewportStageWidthVp = Math.max(160, Math.round(options.stageWidthVp));
      }
      if (options.stageHeightVp !== undefined && options.stageHeightVp > 0) {
        this.viewportStageHeightVp = Math.max(90, Math.round(options.stageHeightVp));
      }
      if (
        options.stageWidthVp !== undefined && options.stageWidthVp > 0 &&
        options.stageHeightVp !== undefined && options.stageHeightVp > 0
      ) {
        this.viewportStageMeasured = true;
      }
      if (options.devicePixelRatio !== undefined && Number.isFinite(options.devicePixelRatio)) {
        this.viewportDevicePixelRatio = Math.max(1.0, Math.min(4.0, options.devicePixelRatio));
      }
      if (options.remoteVideoEnabled !== undefined) {
        this.viewportRemoteVideoEnabled = options.remoteVideoEnabled;
      }
      if (options.windowVisible !== undefined) {
        this.viewportWindowVisible = options.windowVisible;
      }
      if (options.localParticipantPresent !== undefined) {
        this.viewportLocalParticipantPresent = options.localParticipantPresent;
      }
      if (options.localScreenSharePresent !== undefined) {
        this.viewportLocalScreenSharePresent = options.localScreenSharePresent;
      }
      if (options.shareParticipantIdentity !== undefined) {
        this.viewportShareParticipantIdentity = options.shareParticipantIdentity.trim();
      }
      if (options.shareTrackSid !== undefined) {
        this.viewportShareTrackSid = options.shareTrackSid.trim();
      }
      if (options.detachedShareActive !== undefined) {
        this.viewportDetachedShareActive = options.detachedShareActive;
      }
      if (options.detachedShareWidthVp !== undefined) {
        this.viewportDetachedShareWidthVp = Math.max(0, Math.round(options.detachedShareWidthVp));
      }
      if (options.detachedShareHeightVp !== undefined) {
        this.viewportDetachedShareHeightVp = Math.max(0, Math.round(options.detachedShareHeightVp));
      }
      if (options.detachedShareParticipantIdentity !== undefined) {
        this.viewportDetachedShareParticipantIdentity = options.detachedShareParticipantIdentity.trim();
      }
      if (options.detachedShareTrackSid !== undefined) {
        this.viewportDetachedShareTrackSid = options.detachedShareTrackSid.trim();
      }
    }
    this.applyCurrentViewportMediaPlan();
  }

  public setWhiteboardViewportActive(active: boolean): void {
    if (this.whiteboardViewportActive === active) {
      return;
    }
    this.whiteboardViewportActive = active;
    this.applyCurrentViewportMediaPlan();
  }

  public getViewportMediaPlanSnapshot(): NativeViewportMediaPlan {
    const visible: Array<string> = this.viewportVisibleIdentities.slice(0);
    if (visible.length === 0 && this.viewportRemoteVideoEnabled && this.viewportMaxTiles > 0) {
      for (let i: number = 0; i < this.state.participants.length && visible.length < this.viewportMaxTiles; i++) {
        visible.push(this.state.participants[i].identity);
      }
    }
    // A native pin changes the demand plan to speaker mode. In a paged grid
    // the UI applies the pin within its current window instead.
    const rawPinned: string = this.viewportLayoutMode === 0 ? '' : (this.state.pinnedParticipantId.length > 0
      ? this.state.pinnedParticipantId
      : this.state.spotlightParticipantId).trim();
    const pinnedIsLocal: boolean = rawPinned.length > 0 &&
      (rawPinned === 'local' || (this.state.localIdentity.length > 0 && rawPinned === this.state.localIdentity));
    const pinnedLocalTarget: number = pinnedIsLocal ? KernelLocalVideoTarget.CAMERA : KernelLocalVideoTarget.NONE;
    const pinnedRemote: string = pinnedIsLocal ? '' : rawPinned;
    const effectiveWindowVisible: boolean = this.viewportWindowVisible && this.remoteControlForeground;
    const effectiveRemoteVideo: boolean =
      this.viewportRemoteVideoEnabled && effectiveWindowVisible && !this.whiteboardViewportActive;
    return {
      maxVisibleVideoTiles: this.viewportMaxTiles,
      preferredMaxWidth: this.viewportWidth,
      preferredMaxHeight: this.viewportHeight,
      preferredFps: 24,
      pinnedIdentity: pinnedRemote,
      visibleIdentities: visible,
      layoutMode: this.mapKernelLayoutMode(this.viewportLayoutMode),
      page: this.viewportPage,
      pageSize: this.viewportPageSize,
      stageWidth: this.viewportStageWidthVp,
      stageHeight: this.viewportStageHeightVp,
      devicePixelRatio: this.viewportDevicePixelRatio,
      remoteVideoEnabled: effectiveRemoteVideo,
      windowVisible: effectiveWindowVisible,
      localParticipantPresent: this.viewportLocalParticipantPresent,
      localScreenSharePresent: this.viewportLocalScreenSharePresent,
      pinnedLocalTarget: pinnedLocalTarget,
      shareParticipantIdentity: this.viewportShareParticipantIdentity,
      shareTrackSid: this.viewportShareTrackSid,
      detachedShareActive: this.viewportDetachedShareActive && effectiveRemoteVideo,
      detachedShareWidth: this.viewportDetachedShareWidthVp,
      detachedShareHeight: this.viewportDetachedShareHeightVp,
      detachedShareParticipantIdentity: this.viewportDetachedShareParticipantIdentity,
      detachedShareTrackSid: this.viewportDetachedShareTrackSid
    };
  }

  public getMediaPlanSummaryJson(): string {
    const plan: NativeViewportMediaPlan = this.getViewportMediaPlanSnapshot();
    const out: Record<string, Object> = {};
    out['layoutMode'] = this.viewportLayoutMode;
    out['page'] = this.viewportPage;
    out['maxVisibleVideoTiles'] = plan.maxVisibleVideoTiles;
    out['preferredMaxWidth'] = plan.preferredMaxWidth;
    out['preferredMaxHeight'] = plan.preferredMaxHeight;
    out['preferredFps'] = plan.preferredFps;
    out['pinnedIdentity'] = plan.pinnedIdentity;
    out['visibleCount'] = plan.visibleIdentities.length;
    out['visibleIdentities'] = plan.visibleIdentities;
    out['remoteVideoEnabled'] = plan.remoteVideoEnabled === true;
    out['whiteboardViewportActive'] = this.whiteboardViewportActive;
    return JSON.stringify(out);
  }

  private applyCurrentViewportMediaPlan(force: boolean = false): void {
    if (this.roomHandle <= 0 || !this.state.connected) {
      return;
    }
    const plan: NativeViewportMediaPlan = this.getViewportMediaPlanSnapshot();
    const planKey: string = `${this.roomHandle}|${JSON.stringify(plan)}`;
    if (!force && planKey === this.lastAppliedViewportPlanKey) {
      return;
    }
    this.setViewportMediaPlan(plan);
  }

  public getChatRecipientSid(identity: string): string {
    return this.roster.sid(identity) ?? '';
  }

  public sendChatMessage(
    text: string,
    attachment: ChatAttachmentMetadata | null = null,
    recipientIdentity: string = ''
  ): void {
    const generation = this.currentRoomGeneration;
    const trimmed: string = text.trim();
    if (trimmed.length === 0 && attachment === null) {
      return;
    }
    const cleanRecipient: string = recipientIdentity.trim();
    const isPrivate: boolean = cleanRecipient.length > 0;
    const recipient = isPrivate && attachment !== null ? this.makeParticipantKey(cleanRecipient) : null;
    if (generation !== this.currentRoomGeneration) return;
    const msgId: string = util.generateRandomUUID(true);
    const now: number = Date.now();
    this.chatSeq++;
    const msg: ChatMessage = {
      messageId: msgId,
      senderIdentity: this.state.localIdentity,
      senderName: this.findLocalDisplayName(),
      text: trimmed,
      timestampMs: now,
      isLocal: true,
      attachment: attachment,
      displayOrder: ++this.chatDisplayOrderCounter,
      wireMessageId: msgId,
      wireSeq: this.chatSeq,
      isPrivate: isPrivate,
      recipientIdentity: cleanRecipient,
      recalled: false,
      transferProgress: attachment !== null ? 0 : undefined,
      transferFailed: false
    };
    this.pushChatMessage(msg);
    this.notifyState();

    if (generation === this.currentRoomGeneration && this.roomHandle > 0 && !msg.recalled) {
      const dest: Array<string> = isPrivate ? [cleanRecipient] : [];
      if (trimmed.length > 0) {
        const textWire: string = BusinessNativeBridge.chatBuildTextJson(
          msgId,
          trimmed,
          msg.wireSeq ?? 0,
          isPrivate,
          cleanRecipient
        );
        if (textWire.length > 0) {
          KernelNativeBridge.roomPublishDataPacket(
            this.roomHandle,
            TOPIC_CHAT,
            this.toArrayBuffer(this.encoder.encodeInto(textWire)),
            true,
            dest
          );
          if (!isPrivate && attachment === null) {
            this.danmakuPollController.onLocalPublicChat(msgId, trimmed);
          }
        }
      }
      if (attachment !== null && !msg.recalled && generation === this.currentRoomGeneration) {
        this.chatTransferSession?.enqueue(msg, recipient);
      }
    }
  }

  private createTransfers(gen: number, room: number): MeetingAttachmentTransfers {
    return new MeetingAttachmentTransfers(new ChatTransferSession(), {
      localIdentity: this.state.localIdentity, roster: this.roster, tasks: this.tasks,
      current: (): boolean => gen === this.currentRoomGeneration && room === this.roomHandle,
      ownsPeer: (peer: NativeParticipantIdentityKey): boolean =>
        KernelNativeBridge.roomHasRemoteParticipant(room, peer.identity, peer.sid),
      connected: (): boolean => this.state.connected && !this.state.reconnecting,
      cacheDir: (): string => this.context.cacheDir,
      peers: (): Array<string> => this.collectRemoteIdentities(),
      buffered: (): number => KernelNativeBridge.roomGetReliableBufferedAmount(room),
      send: (json: string, destinations: Array<string>): void => {
        KernelNativeBridge.roomPublishDataPacket(room, TOPIC_CHAT, this.toArrayBuffer(this.encoder.encodeInto(json)),
          true, destinations);
      },
      push: (message: ChatMessage): void => this.pushChatMessage(message),
      order: (): number => ++this.chatDisplayOrderCounter,
      changed: (): void => {
        this.markChatMutated();
        this.notifyState();
      }
    });
  }

  private recallEntry(message: ChatMessage): void {
    message.recalled = true;
    this.chatTransferSession?.recall(message);
    message.text = '';
    message.attachment = null;
    message.transferProgress = undefined;
    message.transferFailed = false;
  }

  public recallChatMessage(messageId: string): void {
    const target = this.state.chatMessages.find((m: ChatMessage): boolean =>
      m.messageId === messageId && m.isLocal && !m.recalled);
    if (!target) return;
    const gen = this.currentRoomGeneration;
    const room = this.roomHandle;
    const isPrivate = target.isPrivate === true;
    const toId = target.recipientIdentity ?? '';
    const ids: Array<string> = [];
    if (target.attachment === null || target.text.length > 0) ids.push(target.wireMessageId ?? messageId);
    if (target.attachment !== null && (target.wireSeq ?? 0) > 0) ids.push(`attachment-seq/${target.wireSeq}`);
    if (room <= 0 || (isPrivate && !toId) || ids.length === 0) return;
    // Keep the original attempt available for a retry if reliable publish fails.
    for (const id of ids) {
      if (gen !== this.currentRoomGeneration || room !== this.roomHandle || target.recalled) return;
      const wire = BusinessNativeBridge.chatBuildRecallJson(id, isPrivate, toId);
      if (!wire) return;
      KernelNativeBridge.roomPublishDataPacket(room, TOPIC_CHAT,
        this.toArrayBuffer(this.encoder.encodeInto(wire)), true, isPrivate ? [toId] : []);
    }
    if (gen !== this.currentRoomGeneration || room !== this.roomHandle || target.recalled ||
      !this.state.chatMessages.includes(target)) return;
    this.recallEntry(target);
    this.markChatMutated();
    this.notifyState();
  }

  public setWhiteboardLocked(locked: boolean): boolean {
    if (this.roomHandle <= 0) {
      return false;
    }
    try {
      KernelNativeBridge.roomWhiteboardSetLocked(this.roomHandle, locked);
      return true;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'setWhiteboardLocked', err as Object);
      return false;
    }
  }

  public setWhiteboardWritersOpen(open: boolean): boolean {
    if (this.roomHandle <= 0) {
      return false;
    }
    try {
      KernelNativeBridge.roomWhiteboardSetWritersOpen(this.roomHandle, open);
      return true;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'setWhiteboardWritersOpen', err as Object);
      return false;
    }
  }

  public sendParticipantMediaModeration(
    targetIdentities: Array<string>,
    cameraOn: boolean | null,
    micOn: boolean | null
  ): boolean {
    if (this.roomHandle <= 0 || (cameraOn === null && micOn === null)) {
      return false;
    }
    const cleanTargets: Array<string> = [];
    for (let i: number = 0; i < targetIdentities.length; i++) {
      const id: string = targetIdentities[i].trim();
      if (id.length > 0 && id !== this.state.localIdentity && !id.startsWith('lk-agent-')) {
        cleanTargets.push(id);
      }
    }
    if (cleanTargets.length === 0) {
      return false;
    }
    const pbPayload: ArrayBuffer = MeetingModerationCodec.encodeStreamOperate(
      this.state.localIdentity,
      cleanTargets,
      cameraOn !== null,
      cameraOn === true,
      micOn !== null,
      micOn === true
    );
    try {
      KernelNativeBridge.roomPublishDataPacket(this.roomHandle, '', pbPayload, true, cleanTargets);
      KernelNativeBridge.roomPublishDataPacket(this.roomHandle, TOPIC_CONTROL, pbPayload, true, cleanTargets);
      return true;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'sendParticipantMediaModeration', err as Object);
      return false;
    }
  }

  public toggleHandRaised(): boolean {
    return this.setLocalHandRaised(!this.state.handRaised);
  }

  public setLocalHandRaised(raised: boolean): boolean {
    this.state.handRaised = raised;
    for (let i: number = 0; i < this.state.participants.length; i++) {
      const p: ParticipantUiState = this.state.participants[i];
      if (p.isLocal || (this.state.localIdentity.length > 0 && p.identity === this.state.localIdentity)) {
        p.handRaised = raised;
      }
    }
    this.notifyState();

    if (this.roomHandle > 0 && this.state.connected) {
      const controlJson: string = MeetingModerationCodec.encodeHandControl(raised);
      if (controlJson.length > 0) {
        const controlBytes: Uint8Array = this.encoder.encodeInto(controlJson);
        try {
          KernelNativeBridge.roomPublishDataPacket(
            this.roomHandle,
            TOPIC_CONTROL,
            this.toArrayBuffer(controlBytes),
            true,
            []
          );
        } catch (err) {
          CohavoraLogger.warn(LOG_TAG, 'publishHandControl', err as Object);
        }
      }
      const packet: ModerationPacket = {
        command: raised ? ModerationCommandType.RAISE_HAND : ModerationCommandType.LOWER_HAND,
        senderIdentity: this.state.localIdentity,
        targetIdentity: this.state.localIdentity,
        valueBool: raised,
        timestampMs: Date.now()
      };
      const modJson: string = MeetingModerationCodec.encode(packet);
      if (modJson.length > 0) {
        const modBytes: Uint8Array = this.encoder.encodeInto(modJson);
        try {
          KernelNativeBridge.roomPublishDataPacket(
            this.roomHandle,
            TOPIC_MODERATION,
            this.toArrayBuffer(modBytes),
            true,
            []
          );
        } catch (err) {
          CohavoraLogger.warn(LOG_TAG, 'publishHandModeration', err as Object);
        }
      }
    }
    return raised;
  }

  public sendModerationCommand(
    command: ModerationCommandType,
    targetIdentity: string = '',
    valueBool: boolean = true
  ): void {
    if (
      command === ModerationCommandType.RAISE_HAND &&
      (targetIdentity.length === 0 || targetIdentity === this.state.localIdentity)
    ) {
      this.setLocalHandRaised(valueBool);
      return;
    }
    if (
      command === ModerationCommandType.LOWER_HAND &&
      targetIdentity === this.state.localIdentity
    ) {
      this.setLocalHandRaised(false);
      return;
    }
    if (command === ModerationCommandType.LOWER_HAND) {
      let localChanged: boolean = false;
      if (targetIdentity.length === 0 && this.state.handRaised) {
        this.state.handRaised = false;
        localChanged = true;
      }
      for (let i: number = 0; i < this.state.participants.length; i++) {
        const p: ParticipantUiState = this.state.participants[i];
        if (targetIdentity.length === 0 || p.identity === targetIdentity) {
          if (p.handRaised) {
            p.handRaised = false;
            localChanged = true;
          }
        }
      }
      if (localChanged) {
        this.notifyState();
      }
    }
    if (this.roomHandle <= 0) {
      return;
    }
    const activeHost: string = this.effectiveHostIdentity();
    if (
      command === ModerationCommandType.MUTE_PARTICIPANT ||
      command === ModerationCommandType.REMOVE_PARTICIPANT
    ) {
      if (!MeetingModerationCodec.authorizeAction(
        false,
        this.state.localIdentity,
        this.state.localIdentity,
        targetIdentity,
        activeHost,
        this.currentCoHostIdentities,
        command === ModerationCommandType.REMOVE_PARTICIPANT
          ? MOD_ACTION_REMOVE_PARTICIPANT
          : MOD_ACTION_MUTE_PARTICIPANT
      )) {
        return;
      }
    } else if (command === ModerationCommandType.END_MEETING_FOR_ALL) {
      if (!MeetingModerationCodec.authorizeAction(
        false,
        this.state.localIdentity,
        this.state.localIdentity,
        '',
        activeHost,
        this.currentCoHostIdentities,
        MOD_ACTION_END_MEETING_FOR_ALL
      )) {
        return;
      }
    } else if (
      command === ModerationCommandType.MUTE_ALL ||
      command === ModerationCommandType.UNMUTE_ALL ||
      command === ModerationCommandType.SPOTLIGHT
    ) {
      if (!MeetingModerationCodec.authorizeAction(
        false,
        this.state.localIdentity,
        this.state.localIdentity,
        targetIdentity,
        activeHost,
        this.currentCoHostIdentities,
        MOD_ACTION_UNMUTE_ALL
      )) {
        return;
      }
    }
    const packet: ModerationPacket = {
      command: command,
      senderIdentity: this.state.localIdentity,
      targetIdentity: targetIdentity,
      valueBool: valueBool,
      timestampMs: Date.now()
    };
    const encoded: string = MeetingModerationCodec.encode(packet);
    const bytes: Uint8Array = this.encoder.encodeInto(encoded);
    try {
      KernelNativeBridge.roomPublishDataPacket(
        this.roomHandle,
        TOPIC_MODERATION,
        this.toArrayBuffer(bytes),
        true,
        []
      );
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'sendModerationCommand', err as Object);
    }
    if (
      command === ModerationCommandType.MUTE_ALL ||
      command === ModerationCommandType.UNMUTE_ALL ||
      command === ModerationCommandType.MUTE_PARTICIPANT
    ) {
      const targets: Array<string> = [];
      if (targetIdentity.length > 0) {
        if (MeetingModerationCodec.authorizeAction(
          false,
          this.state.localIdentity,
          this.state.localIdentity,
          targetIdentity,
          activeHost,
          this.currentCoHostIdentities,
          MOD_ACTION_STREAM_OPERATE
        )) {
          targets.push(targetIdentity);
        }
      } else {
        for (let i: number = 0; i < this.state.participants.length; i++) {
          const p = this.state.participants[i];
          if (
            !p.isLocal &&
            p.identity.length > 0 &&
            !p.identity.startsWith('lk-agent-') &&
            MeetingModerationCodec.authorizeAction(
              false,
              this.state.localIdentity,
              this.state.localIdentity,
              p.identity,
              activeHost,
              this.currentCoHostIdentities,
              MOD_ACTION_STREAM_OPERATE
            )
          ) {
            targets.push(p.identity);
          }
        }
      }
      if (targets.length === 0) {
        return;
      }
      const micOnEntry: boolean = command === ModerationCommandType.UNMUTE_ALL;
      const pbPayload: ArrayBuffer = MeetingModerationCodec.encodeStreamOperateMicrophone(
        this.state.localIdentity,
        targets,
        micOnEntry
      );
      const destIdentities: Array<string> = targetIdentity.length > 0 ? [targetIdentity] : [];
      KernelNativeBridge.roomPublishDataPacket(
        this.roomHandle,
        '',
        pbPayload,
        true,
        destIdentities
      );
      KernelNativeBridge.roomPublishDataPacket(
        this.roomHandle,
        TOPIC_CONTROL,
        pbPayload,
        true,
        destIdentities
      );
    }
  }

  public ensureWhiteboardReady(): void {
    this.refreshHostAndSidFromNativeRoom();
  }

  public updateMeetingHost(meetingId: string, hostIdentity: string): void {
    const cleanHost: string = hostIdentity.trim();
    if (this.roomHandle <= 0 || this.state.meetingId !== meetingId || cleanHost.length === 0) {
      return;
    }
    if (this.trustedHostIdentity !== cleanHost || this.state.hostIdentity !== cleanHost) {
      this.trustedHostIdentity = cleanHost;
      this.state.hostIdentity = cleanHost;
      this.currentCoHostIdentities = this.currentCoHostIdentities.filter((id: string) => id !== cleanHost);
      this.applyResolvedRolesToState();
      this.notifyState();
    }
    if (this.state.connected) {
      this.ensureWhiteboardConfigured();
      this.ensureDanmakuPollConfigured();
    }
  }

  public getWhiteboardEditTarget(): WhiteboardEditTarget | null {
    const target = this.whiteboardEditTarget;
    return this.whiteboardHandle > 0 && this.state.connected && target !== null &&
      target.roomGeneration === this.currentRoomGeneration ? target : null;
  }

  public addWhiteboardStroke(stroke: WhiteboardStroke, target: WhiteboardEditTarget): void {
    if (!target || target !== this.getWhiteboardEditTarget()) {
      return;
    }
    const wireStroke: NativeWhiteboardStrokeInput = {
      id: stroke.id,
      authorId: stroke.authorId,
      tool: stroke.tool,
      colorArgb: stroke.colorArgb,
      widthNormalized: stroke.widthNormalized,
      points: stroke.points,
      createdAtMs: stroke.createdAtMs,
      text: stroke.text
    };
    KernelNativeBridge.whiteboardAddStroke(this.whiteboardHandle, wireStroke);
  }

  public eraseWhiteboardObject(objectId: string, target: WhiteboardEditTarget): void {
    if (!target || target !== this.getWhiteboardEditTarget() || objectId.trim().length === 0) {
      return;
    }
    KernelNativeBridge.whiteboardEraseObject(this.whiteboardHandle, objectId.trim());
  }

  public addWhiteboardPage(): void {
    if (this.whiteboardHandle <= 0) {
      return;
    }
    const existingIds: Set<string> = new Set<string>();
    for (let i: number = 0; i < this.whiteboardScene.pages.length; i++) {
      existingIds.add(this.whiteboardScene.pages[i].pageId);
    }
    let idx: number = this.whiteboardScene.pages.length + 1;
    while (existingIds.has(`page-${idx}`)) {
      idx += 1;
    }
    KernelNativeBridge.whiteboardAddPage(this.whiteboardHandle, `page-${idx}`);
  }

  public selectWhiteboardPage(pageId: string): void {
    if (this.whiteboardHandle <= 0 || pageId.trim().length === 0) {
      return;
    }
    KernelNativeBridge.whiteboardSelectPage(this.whiteboardHandle, pageId.trim());
  }

  public undoWhiteboard(): void {
    if (this.whiteboardHandle <= 0) {
      return;
    }
    KernelNativeBridge.whiteboardUndo(this.whiteboardHandle);
  }

  public redoWhiteboard(): void {
    if (this.whiteboardHandle <= 0) {
      return;
    }
    KernelNativeBridge.whiteboardRedo(this.whiteboardHandle);
  }

  public clearWhiteboard(): void {
    if (this.whiteboardHandle <= 0) {
      return;
    }
    KernelNativeBridge.whiteboardClear(this.whiteboardHandle);
  }

  public publishDtmf(
    digit: string,
    code: number,
    destinationIdentities: Array<string> = []
  ): boolean {
    if (!this.state.connected || this.roomHandle <= 0 || this.state.e2eeEnabled) {
      return false;
    }
    const validTargets: Array<string> = [];
    for (let i: number = 0; i < destinationIdentities.length; i++) {
      const id: string = destinationIdentities[i].trim();
      if (id.length > 0 && id !== this.state.localIdentity && validTargets.indexOf(id) < 0) {
        validTargets.push(id);
      }
    }
    if (validTargets.length === 0) {
      return false;
    }
    try {
      KernelNativeBridge.roomPublishDtmf(this.roomHandle, code, digit, validTargets);
      return true;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'sendDtmfTone', err as Object);
      return false;
    }
  }

  public async setCaptionsEnabled(enabled: boolean, languageCode: 'zh' | 'en' = 'zh'): Promise<void> {
    const generation: number = this.currentRoomGeneration;
    this.captionRequestSeq += 1;
    const request: number = this.captionRequestSeq;
    const current = (): boolean => generation === this.currentRoomGeneration && request === this.captionRequestSeq;
    const cleanTarget: string = this.state.captionSettings.targetLanguage.trim().length > 0
      ? this.state.captionSettings.targetLanguage.trim()
      : (this.settings.copilotTranslateTargetLang.trim().length > 0
          ? this.settings.copilotTranslateTargetLang.trim()
          : 'zh-CN');
    const wantTranslation: boolean = this.state.captionSettings.translationEnabled || this.settings.copilotTranslateEnabled;
    this.state.captionSettings = {
      enabled: enabled,
      sourceLanguage: languageCode,
      translationEnabled: wantTranslation,
      targetLanguage: cleanTarget,
      fontSizeSp: this.state.captionSettings.fontSizeSp
    };
    if (!enabled) {
      if (this.micCaptureHandle > 0) {
        try { KernelNativeBridge.micCaptureAttachOfflineAsr(this.micCaptureHandle, 0, '', ''); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'captionsOffDetachAsr', err as Object); }
      }
      this.activeRoomTranslationOverride = undefined;
      this.offlineSpeech.stop();
      this.captionAgentController.stop();
      this.standaloneTranslationQueue.stop();
      await this.speechEngine.stop();
      if (!current()) return;
      this.syncMicSpeechPcmCallback();
      this.speechMode = MeetingSpeechMode.OFF;
      this.speechStatusText = '';
      this.notifyState();
      return;
    }

    this.speechMode = MeetingSpeechMode.STARTING;
    this.speechStatusText = AppStrings.get('speech_listening');
    this.notifyState();
    if (!current()) return;

    let started: boolean = false;
    if (this.settings.asrEngineMode === 'offline_auto') {
      started = await this.offlineSpeech.start(
        this.context,
        languageCode,
        (ev: OfflineAsrCaptionEvent) => {
          if (current()) this.handleOfflineAsrCaption(ev);
        }
      );
      // A retired load also resolves false. Only the current request can fall back.
      if (!current()) return;
      if (started) {
        await this.speechEngine.stop();
        if (!current()) return;
        this.syncMicSpeechPcmCallback();
        if (this.micCaptureHandle > 0) {
          const asrHandle: number = this.offlineSpeech.getHandle();
          if (asrHandle > 0) {
            try {
              KernelNativeBridge.micCaptureAttachOfflineAsr(
                this.micCaptureHandle,
                asrHandle,
                '',
                String(this.speechMicEpoch)
              );
            } catch (err) {
              CohavoraLogger.warn(LOG_TAG, 'captionsOnAttachOfflineAsr', err as Object);
            }
          }
        }
        this.speechStatusText = AppStrings.get('speech_offline_vosk');
        this.syncRemoteAudioPcmDemand();
      }
    }
    if (!started) {
      if (this.micCaptureHandle > 0) {
        try { KernelNativeBridge.micCaptureAttachOfflineAsr(this.micCaptureHandle, 0, '', ''); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'captionsFallbackDetachAsr', err as Object); }
      }
      this.offlineSpeech.stop();
      this.syncRemoteAudioPcmDemand();
      await this.speechEngine.start(languageCode);
      if (!current()) return;
      started = this.speechEngine.isRunning();
      this.syncMicSpeechPcmCallback();
      if (started) {
        this.speechStatusText = AppStrings.get('speech_core_kit');
      }
    }

    this.state.captionSettings.enabled = started;
    this.speechMode = started ? MeetingSpeechMode.DEVICE : MeetingSpeechMode.FAILED;
    if (!started) {
      if (this.micCaptureHandle > 0) {
        try { KernelNativeBridge.micCaptureAttachOfflineAsr(this.micCaptureHandle, 0, '', ''); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'captionsFailedDetachAsr', err as Object); }
      }
      this.syncMicSpeechPcmCallback();
      this.speechStatusText = AppStrings.get('speech_agent_failed');
    } else if (
      wantTranslation &&
      !this.state.e2eeEnabled &&
      (
        !this.captionAgentController.isConnected() ||
        !this.settings.aiPreferRoomAgentTranslation ||
        this.settings.translationWorkingMode === AiTranslationWorkingMode.LOCAL_ONLY
      )
    ) {
      this.configureStandaloneTranslationQueue(cleanTarget);
    }
    this.notifyState();
  }

  public setPreLeaveTranscriptHook(hook: ((snapshot: MeetingUiState) => void) | null): void {
    this.preLeaveTranscriptHook = hook;
  }

  public setCaptionAgentCredRequester(
    fn: ((meetingId: string, forceTakeover: boolean, targetLanguage: string) => Promise<Record<string, Object> | null>) | null
  ): void {
    this.captionAgentCredRequester = fn;
  }

  public setParticipantNameResolver(fn: ((identity: string) => string) | null): void {
    this.participantNameResolver = fn;
    this.refreshResolvedParticipantNames();
  }

  public refreshResolvedParticipantNames(): void {
    if (this.roster.refreshNames(this.state, (id: string): string => this.resolveEffectiveRemoteName(id, ''))) {
      this.notifyState();
    }
  }

  public getSpeechMode(): MeetingSpeechMode {
    return this.speechMode;
  }

  public getSpeechStatusText(): string {
    return this.speechStatusText;
  }

  public setVoiceInputPcmTap(tap: ((pcm16kMono: ArrayBuffer) => void) | null): void {
    this.voiceInputPcmTap = tap;
    this.syncMicSpeechPcmCallback();
  }

  public isVoiceInputMicTapActive(): boolean {
    return this.micCaptureHandle > 0 && this.state.connected && this.state.micEnabled;
  }

  public getTranscriptAggregator(): LiveTranscriptAggregator {
    return this.transcriptAggregator;
  }

  public async setTranslationEnabled(enabled: boolean, targetLanguage: string = ''): Promise<void> {
    const cleanTarget: string = targetLanguage.trim().length > 0
      ? targetLanguage.trim()
      : (this.state.captionSettings.targetLanguage.trim().length > 0
          ? this.state.captionSettings.targetLanguage.trim()
          : (this.settings.copilotTranslateTargetLang.trim().length > 0
              ? this.settings.copilotTranslateTargetLang.trim()
              : 'zh-CN'));
    this.state.captionSettings = {
      enabled: this.state.captionSettings.enabled,
      sourceLanguage: this.state.captionSettings.sourceLanguage,
      translationEnabled: enabled,
      targetLanguage: cleanTarget,
      fontSizeSp: this.state.captionSettings.fontSizeSp
    };
    if (!enabled || this.state.e2eeEnabled) {
      this.standaloneTranslationQueue.stop();
      if (this.captionAgentController.isConnected()) {
        this.captionAgentController.reconfigureTranslation(
          null,
          this.createRoomAgentTranslationDeliveredCallback(),
          this.createTranslationDegradedCallback()
        );
      }
    } else if (this.state.captionSettings.enabled) {
      this.rebuildRoomAgentTranslation(this.activeRoomTranslationOverride);
    }
    this.notifyState();
  }

  private buildTranslationAgentConfig(targetLang: string): RoomAgentTranslationConfig {
    const transProfile: AiAgentProfile = this.resolveTranslationProfile(this.settings);
    const activeChat: AiAgentProfile = this.resolveActiveChatProfile(this.settings);
    const endpointUrl: string = transProfile.endpointUrl.trim().length > 0
      ? transProfile.endpointUrl.trim()
      : this.settings.assistantEndpointUrl.trim();
    const overrideModel: string = (this.settings.translationModelOverride ?? '').trim();
    const baseModel: string = transProfile.model.trim().length > 0
      ? transProfile.model.trim()
      : this.settings.assistantModel.trim();
    const model: string = overrideModel.length > 0 ? overrideModel : baseModel;
    const apiKey: string = this.resolveTranslationApiKey(this.settings, transProfile, activeChat);
    return {
      endpointUrl: endpointUrl,
      apiKey: apiKey,
      model: model,
      targetLanguage: targetLang.trim(),
      protocol: transProfile.protocol,
      systemPrompt: this.settings.translationSystemPrompt ?? '',
      customHeaders: transProfile.customHeaders,
      connectTimeoutMs: transProfile.connectTimeoutMs,
      idleTimeoutMs: transProfile.idleTimeoutMs
    };
  }

  public rebuildRoomAgentTranslation(
    translationOverride?: RoomAgentTranslationConfig | null
  ): void {
    this.activeRoomTranslationOverride = translationOverride;
    if (!this.state.captionSettings.enabled || this.state.e2eeEnabled) {
      this.standaloneTranslationQueue.stop();
      if (this.captionAgentController.isConnected()) {
        this.captionAgentController.reconfigureTranslation(
          null,
          this.createRoomAgentTranslationDeliveredCallback(),
          this.createTranslationDegradedCallback()
        );
      }
      return;
    }

    const rawTarget: string = translationOverride !== undefined && translationOverride !== null
      ? translationOverride.targetLanguage.trim()
      : this.state.captionSettings.targetLanguage.trim();
    const wantTranslation: boolean = translationOverride === null
      ? false
      : (
          (translationOverride !== undefined && translationOverride !== null && rawTarget.length > 0) ||
          (this.state.captionSettings.translationEnabled && rawTarget.length > 0)
        );
    if (!wantTranslation) {
      this.standaloneTranslationQueue.stop();
      if (this.captionAgentController.isConnected()) {
        this.captionAgentController.reconfigureTranslation(
          null,
          this.createRoomAgentTranslationDeliveredCallback(),
          this.createTranslationDegradedCallback()
        );
      }
      return;
    }

    const useRoomAgentTranslation: boolean = translationOverride !== undefined
      ? (translationOverride !== null)
      : (
          this.settings.aiPreferRoomAgentTranslation &&
          this.settings.translationWorkingMode !== AiTranslationWorkingMode.LOCAL_ONLY
        );
    const effectiveCfg: RoomAgentTranslationConfig =
      translationOverride !== undefined && translationOverride !== null
        ? translationOverride
        : this.buildTranslationAgentConfig(rawTarget);

    if (useRoomAgentTranslation && this.captionAgentController.isConnected()) {
      this.standaloneTranslationQueue.stop();
      this.captionAgentController.reconfigureTranslation(
        effectiveCfg,
        this.createRoomAgentTranslationDeliveredCallback(),
        this.createTranslationDegradedCallback()
      );
      return;
    }

    if (this.captionAgentController.isConnected()) {
      this.captionAgentController.reconfigureTranslation(
        null,
        this.createRoomAgentTranslationDeliveredCallback(),
        this.createTranslationDegradedCallback()
      );
    }
    this.configureStandaloneTranslationQueue(rawTarget, effectiveCfg);
  }

  public async startRoomCaptionAgent(
    forceTakeover: boolean = false,
    targetLanguage: string = '',
    translationOverride?: RoomAgentTranslationConfig | null
  ): Promise<void> {
    if (!this.state.connected || this.roomHandle <= 0 || this.state.e2eeEnabled) {
      this.speechMode = MeetingSpeechMode.FAILED;
      this.speechStatusText = AppStrings.get('speech_agent_failed');
      this.notifyState();
      return;
    }
    if (this.captionAgentCredRequester === null) {
      this.speechMode = MeetingSpeechMode.FAILED;
      this.speechStatusText = AppStrings.get('speech_agent_failed');
      this.notifyState();
      return;
    }
    if (translationOverride !== undefined && translationOverride !== null) {
      if (!MeetingCaptionTranslator.validateConfig(translationOverride)) {
        this.speechMode = MeetingSpeechMode.FAILED;
        this.speechStatusText = AppStrings.get('speech_agent_failed');
        this.notifyState();
        return;
      }
    }
    const gen: number = this.currentRoomGeneration;
    const targetMeetingId: string = this.state.meetingId;
    this.activeRoomTranslationOverride = translationOverride;
    const cleanTarget: string = targetLanguage.trim().length > 0
      ? targetLanguage.trim()
      : (
          translationOverride !== undefined && translationOverride !== null && translationOverride.targetLanguage.trim().length > 0
            ? translationOverride.targetLanguage.trim()
            : (this.state.captionSettings.translationEnabled ? this.state.captionSettings.targetLanguage.trim() : '')
        );
    const langCode: 'zh' | 'en' = this.state.captionSettings.sourceLanguage === 'en' ? 'en' : 'zh';
    if (!this.state.captionSettings.enabled) {
      await this.setCaptionsEnabled(true, langCode);
      if (
        gen !== this.currentRoomGeneration ||
        !this.state.connected ||
        this.roomHandle <= 0 ||
        this.state.e2eeEnabled ||
        !this.state.captionSettings.enabled
      ) {
        return;
      }
    }

    this.speechMode = MeetingSpeechMode.STARTING;
    this.speechStatusText = AppStrings.get('speech_agent_connecting');
    this.notifyState();

    const resp: Record<string, Object> | null = await this.captionAgentCredRequester(
      targetMeetingId,
      forceTakeover,
      cleanTarget
    );
    if (
      gen !== this.currentRoomGeneration ||
      !this.state.connected ||
      this.roomHandle <= 0 ||
      this.state.e2eeEnabled ||
      this.state.meetingId !== targetMeetingId
    ) {
      return;
    }
    if (resp === null) {
      this.speechMode = MeetingSpeechMode.FAILED;
      this.speechStatusText = AppStrings.get('speech_agent_failed');
      this.notifyState();
      return;
    }
    if (resp['conflict'] === true) {
      this.speechMode = MeetingSpeechMode.CONFLICT;
      this.speechStatusText = AppStrings.get('speech_agent_conflict');
      this.notifyState();
      return;
    }
    const livekitUrl: string = typeof resp['url'] === 'string' ? resp['url'] as string : '';
    const livekitToken: string = typeof resp['token'] === 'string' ? resp['token'] as string : '';
    if (livekitUrl.length === 0 || livekitToken.length === 0) {
      this.speechMode = MeetingSpeechMode.FAILED;
      this.speechStatusText = AppStrings.get('speech_agent_failed');
      this.notifyState();
      return;
    }

    const useRoomAgentTranslation: boolean = translationOverride !== undefined
      ? (translationOverride !== null)
      : (
          this.settings.aiPreferRoomAgentTranslation &&
          this.settings.translationWorkingMode !== AiTranslationWorkingMode.LOCAL_ONLY
        );
    let translationCfg: RoomAgentTranslationConfig | null = null;
    if (translationOverride === null) {
      this.standaloneTranslationQueue.stop();
    } else if (cleanTarget.length > 0) {
      const candidateCfg: RoomAgentTranslationConfig =
        translationOverride !== undefined && translationOverride !== null
          ? translationOverride
          : this.buildTranslationAgentConfig(cleanTarget);
      if (useRoomAgentTranslation) {
        this.standaloneTranslationQueue.stop();
        translationCfg = candidateCfg;
      } else {
        this.configureStandaloneTranslationQueue(cleanTarget, candidateCfg);
      }
    } else {
      this.standaloneTranslationQueue.stop();
    }

    this.captionAgentController.start(
      {
        meetingId: targetMeetingId,
        meetingNumber: this.state.meetingNumber,
        title: this.state.title,
        livekitUrl: livekitUrl,
        livekitToken: livekitToken,
        hostUserId: '',
        e2eeRequired: this.state.e2eeEnabled
      },
      translationCfg,
      this.createRoomAgentTranslationDeliveredCallback(),
      this.createTranslationDegradedCallback(),
      () => {
        if (gen !== this.currentRoomGeneration) {
          return;
        }
        this.speechMode = MeetingSpeechMode.ROOM_AGENT;
        this.speechStatusText = AppStrings.get('speech_agent_active');
        this.state.captionSettings.enabled = true;
        this.notifyState();
      },
      (reason: string) => {
        if (gen !== this.currentRoomGeneration) {
          return;
        }
        this.speechMode = this.offlineSpeech.isRunning() || this.speechEngine.isRunning()
          ? MeetingSpeechMode.DEVICE
          : MeetingSpeechMode.FAILED;
        this.speechStatusText = reason;
        this.notifyState();
      }
    );
  }

  private createRoomAgentTranslationDeliveredCallback(): (
    job: RoomAgentTranslationJob,
    translatedText: string,
    degraded: boolean
  ) => void {
    return (job: RoomAgentTranslationJob, translatedText: string, degraded: boolean): void => {
      const cleanTrans: string = translatedText.trim();
      const isTranslated: boolean = cleanTrans.length > 0 && cleanTrans !== job.sourceText;
      if (isTranslated) {
        this.transcriptAggregator.applyTranslation(
          job.speakerIdentity,
          job.segmentId,
          cleanTrans,
          job.targetLanguage,
          job.sourceText
        );
        this.notifyState();
      }
      const published: boolean = this.captionAgentController.publishCaption({
        language: isTranslated ? job.targetLanguage : job.sourceLanguage,
        speakerIdentity: job.speakerIdentity,
        speakerName: this.resolveParticipantName(job.speakerIdentity),
        text: isTranslated ? cleanTrans : job.sourceText,
        isFinal: true,
        seq: this.nextSpeechSeq(),
        startTimeMs: Date.now(),
        endTimeMs: Date.now(),
        trackSid: job.trackSid,
        segmentId: job.segmentId,
        isTranslated: isTranslated,
        sourceText: isTranslated ? job.sourceText.slice(0, 512) : '',
        sourceLanguage: job.sourceLanguage
      });
      if (!published) {
        this.handlePublishCaptionFailed();
        return;
      }
      if (degraded) {
        this.handleTranslationDegraded();
      }
    };
  }

  private createTranslationDegradedCallback(): (reason: string) => void {
    return (_reason: string): void => {
      this.handleTranslationDegraded();
    };
  }

  private handleTranslationDegraded(): void {
    this.state.captionSettings = {
      enabled: this.state.captionSettings.enabled,
      sourceLanguage: this.state.captionSettings.sourceLanguage,
      translationEnabled: this.state.captionSettings.translationEnabled,
      targetLanguage: '',
      fontSizeSp: this.state.captionSettings.fontSizeSp
    };
    this.speechStatusText = AppStrings.get('speech_translation_degraded');
    this.notifyState();
  }

  private handlePublishCaptionFailed(): void {
    this.captionRequestSeq += 1;
    this.activeRoomTranslationOverride = undefined;
    if (this.micCaptureHandle > 0) {
      try { KernelNativeBridge.micCaptureAttachOfflineAsr(this.micCaptureHandle, 0, '', ''); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'publishCaptionFailedDetachAsr', err as Object); }
    }
    this.offlineSpeech.stop();
    this.syncRemoteAudioPcmDemand();
    this.captionAgentController.stop();
    this.standaloneTranslationQueue.stop();
    this.speechEngine.stop().catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'publishCaptionFailedStopSpeech', err);
    });
    this.syncMicSpeechPcmCallback();
    this.state.captionSettings = {
      enabled: false,
      sourceLanguage: this.state.captionSettings.sourceLanguage,
      translationEnabled: this.state.captionSettings.translationEnabled,
      targetLanguage: this.state.captionSettings.targetLanguage,
      fontSizeSp: this.state.captionSettings.fontSizeSp
    };
    this.speechMode = MeetingSpeechMode.FAILED;
    this.speechStatusText = AppStrings.get('speech_agent_failed');
    this.notifyState();
  }

  private configureStandaloneTranslationQueue(
    targetLang: string,
    overrideConfig?: RoomAgentTranslationConfig
  ): void {
    const cfg: RoomAgentTranslationConfig = overrideConfig !== undefined
      ? overrideConfig
      : this.buildTranslationAgentConfig(targetLang);
    this.standaloneTranslationQueue.configure(
      cfg,
      (job: RoomAgentTranslationJob, translatedText: string, degraded: boolean) => {
        const cleanTrans: string = translatedText.trim();
        if (cleanTrans.length > 0 && cleanTrans !== job.sourceText) {
          this.transcriptAggregator.applyTranslation(
            job.speakerIdentity,
            job.segmentId,
            cleanTrans,
            job.targetLanguage,
            job.sourceText
          );
          this.notifyState();
        }
        if (degraded) {
          this.handleTranslationDegraded();
        }
      },
      this.createTranslationDegradedCallback()
    );
  }

  private handleOfflineAsrCaption(ev: OfflineAsrCaptionEvent): void {
    const cleanText: string = ev.text.trim();
    if (cleanText.length === 0) {
      return;
    }
    const isLocal: boolean = ev.speakerIdentity.length === 0 ||
      (this.state.localIdentity.length > 0 && ev.speakerIdentity === this.state.localIdentity);
    const speakerId: string = isLocal ? this.state.localIdentity : ev.speakerIdentity;
    const speakerName: string = this.resolveParticipantName(speakerId);
    const isActiveRoomAgent: boolean = this.captionAgentController.isConnected() && !this.state.e2eeEnabled;
    const preferLocalTranslationQueue: boolean =
      !this.settings.aiPreferRoomAgentTranslation ||
      this.settings.translationWorkingMode === AiTranslationWorkingMode.LOCAL_ONLY;
    const shouldTranslateFinal: boolean =
      ev.isFinal &&
      !this.state.e2eeEnabled &&
      this.state.captionSettings.translationEnabled &&
      (!isLocal || this.settings.translationIncludeLocalMic) &&
      this.state.captionSettings.targetLanguage.trim().length > 0 &&
      (
        (isActiveRoomAgent && !preferLocalTranslationQueue && this.captionAgentController.isTranslationActive()) ||
        this.standaloneTranslationQueue.isActive()
      );

    this.transcriptAggregator.ingestSegment(
      speakerId,
      speakerName,
      ev.segmentId,
      cleanText,
      '',
      ev.language,
      Date.now(),
      ev.isFinal && !shouldTranslateFinal,
      false,
      isLocal
    );
    this.notifyState();

    if (isActiveRoomAgent) {
      const published: boolean = this.captionAgentController.publishCaption({
        language: ev.language,
        speakerIdentity: speakerId,
        speakerName: speakerName,
        text: cleanText,
        isFinal: ev.isFinal && (!shouldTranslateFinal || preferLocalTranslationQueue),
        seq: this.nextSpeechSeq(),
        startTimeMs: Date.now(),
        endTimeMs: Date.now(),
        trackSid: isLocal ? this.micTrackSid : ev.trackSid,
        segmentId: ev.segmentId,
        isTranslated: false,
        sourceText: '',
        sourceLanguage: ev.language
      });
      if (!published) {
        this.handlePublishCaptionFailed();
        return;
      }
      if (shouldTranslateFinal) {
        if (!preferLocalTranslationQueue && this.captionAgentController.isTranslationActive()) {
          this.captionAgentController.enqueueTranslation({
            epoch: this.currentRoomGeneration,
            revision: 0,
            speakerIdentity: speakerId,
            trackSid: isLocal ? this.micTrackSid : ev.trackSid,
            segmentId: ev.segmentId,
            sourceText: cleanText,
            sourceLanguage: ev.language,
            isLocal: isLocal,
            targetLanguage: this.state.captionSettings.targetLanguage.trim()
          });
        } else if (this.standaloneTranslationQueue.isActive()) {
          this.standaloneTranslationQueue.enqueue({
            epoch: this.currentRoomGeneration,
            revision: 0,
            speakerIdentity: speakerId,
            trackSid: isLocal ? this.micTrackSid : ev.trackSid,
            segmentId: ev.segmentId,
            sourceText: cleanText,
            sourceLanguage: ev.language,
            isLocal: isLocal,
            targetLanguage: this.state.captionSettings.targetLanguage.trim()
          });
        }
      }
    } else if (shouldTranslateFinal && this.standaloneTranslationQueue.isActive()) {
      this.standaloneTranslationQueue.enqueue({
        epoch: this.currentRoomGeneration,
        revision: 0,
        speakerIdentity: speakerId,
        trackSid: isLocal ? this.micTrackSid : ev.trackSid,
        segmentId: ev.segmentId,
        sourceText: cleanText,
        sourceLanguage: ev.language,
        isLocal: isLocal,
        targetLanguage: this.state.captionSettings.targetLanguage.trim()
      });
    }
  }

  private nextSpeechSeq(): number {
    this.speechSegmentSeq += 1;
    return this.speechSegmentSeq;
  }

  public toggleLocalRecording(): void {
    if (
      this.state.recordingStatus.phase === RecordingPhase.RECORDING ||
      this.state.recordingStatus.phase === RecordingPhase.PAUSED
    ) {
      const preStopPath: string = this.recorder.getStatus().outputPath;
      if (preStopPath.length > 0) {
        this.lastRecordingPath = preStopPath;
      }
      if (this.micCaptureHandle > 0) {
        try { KernelNativeBridge.micCaptureAttachRecorder(this.micCaptureHandle, 0); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'stopRecordingDetachRecorder', err as Object); }
      }
      try {
        this.recorder.stop();
      } finally {
        this.state.recordingStatus = this.recorder.getStatus();
        this.notifyState();
      }
      return;
    } else {
      this.recorder.start(
        this.roomHandle,
        `cohavora_${this.state.meetingNumber || 'meeting'}`,
        true,
        false
      );
      if (this.micCaptureHandle > 0 && this.recorder.getHandle() > 0) {
        try {
          KernelNativeBridge.micCaptureAttachRecorder(this.micCaptureHandle, this.recorder.getHandle());
        } catch (err) {
          CohavoraLogger.warn(LOG_TAG, 'startRecordingAttachRecorder', err as Object);
        }
      }
      this.state.recordingStatus = this.recorder.getStatus();
      if (this.state.recordingStatus.outputPath.length > 0) {
        this.lastRecordingPath = this.state.recordingStatus.outputPath;
      }
    }
    this.notifyState();
  }

  public toggleLocalRecordingPause(): void {
    if (!this.recorder.isRecording()) {
      return;
    }
    if (this.recorder.isPaused()) {
      this.recorder.resume();
    } else {
      this.recorder.pause();
    }
    this.state.recordingStatus = this.recorder.getStatus();
    if (this.state.recordingStatus.outputPath.length > 0) {
      this.lastRecordingPath = this.state.recordingStatus.outputPath;
    }
    this.notifyState();
  }

  private handleEncryptionRevisionChanged(): void {
    this.chatEncryptionRevision += 1;
    if (this.chatTextDedupHandle > 0) {
      try {
        BusinessNativeBridge.chatTextDedupClear(this.chatTextDedupHandle);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'encryptionChangeClearDedup', err as Object);
      }
    }
    if (this.chatTransferSession !== null) {
      this.chatTransferSession.onEncryptionChanged();
    }
    this.mediaEffectsController.setE2eeRequired(this.state.e2eeEnabled);
  }

  public recoverE2eeWithPassphrase(passphrase: string): NativeE2eeStatus | null {
    if (this.roomHandle <= 0 || !this.state.e2eeBackendAvailable) {
      return null;
    }
    if (passphrase.trim().length === 0) return null;
    const bytes: Uint8Array = this.encoder.encodeInto(passphrase);
    const keyBuf: ArrayBuffer = this.toArrayBuffer(bytes);
    try {
      KernelNativeBridge.roomE2eeSetSharedKey(this.roomHandle, keyBuf, 2);
    } finally {
      bytes.fill(0);
      new Uint8Array(keyBuf).fill(0);
    }
    if (!this.state.e2eeEnabled) KernelNativeBridge.roomE2eeSetEnabled(this.roomHandle, true);
    const status: NativeE2eeStatus = KernelNativeBridge.roomE2eeGetStatus(this.roomHandle);
    this.state.e2eeEnabled = status.enabled;
    this.state.e2eeStatusText = 'OK';
    this.state.e2eeRecoveryNeeded = false;
    this.lastE2eeKeyEpoch = status.keyEpoch;
    this.handleEncryptionRevisionChanged();
    this.notifyState();
    KernelNativeBridge.roomE2eeRequestRecovery(this.roomHandle);
    return status;
  }

  public ratchetE2eeKey(keyIndex: number = 0): NativeE2eeRatchetResult | null {
    if (this.roomHandle <= 0 || !this.state.e2eeBackendAvailable) {
      return null;
    }
    const res: NativeE2eeRatchetResult = KernelNativeBridge.roomE2eeRatchetSharedKey(this.roomHandle, keyIndex);
    this.state.e2eeStatusText = 'KEY_RATCHETED';
    this.state.e2eeRecoveryNeeded = false;
    this.handleEncryptionRevisionChanged();
    this.notifyState();
    return res;
  }

  private mapE2eeStateText(state: number): string {
    if (state === 0) return 'NEW';
    if (state === 1) return 'OK';
    if (state === 2) return 'ENCRYPTION_FAILED';
    if (state === 3) return 'DECRYPTION_FAILED';
    if (state === 4) return 'MISSING_KEY';
    if (state === 5) return 'INTERNAL_ERROR';
    if (state === 6) return 'KEY_RATCHETED';
    return `UNKNOWN_${state}`;
  }

  private observeMediaApplication(
    gen: number, startup: boolean, video: boolean, applied: Promise<MediaIntentOutcome>, micRevision: number = 0
  ): void {
    // A withdrawn optional track must not hold the room open until its native
    // ACK. Cancellation and the captured completion race for one observation.
    const observer = startup ? (video ? this.tasks.initialVideo : this.tasks.initialAudio).begin(gen) : null;
    applied.then((outcome: MediaIntentOutcome): void => {
      observer?.finish(outcome.allowed && outcome.effectiveValue && (video ? this.state.cameraEnabled :
        micRevision === this.micRequestRevision && this.state.micEnabled));
    }).catch((err: Object): void => {
      CohavoraLogger.warn(LOG_TAG, 'connectedMediaApply', err);
      observer?.finish(false);
    });
    if (observer === null) return;
    observer.result.then((ready: boolean): void => {
      if (gen !== this.currentRoomGeneration || this.lifecycleDriver === null) return;
      this.consumeLifecycle(gen, this.lifecycleDriver.onTrackStartupResult(
        gen, video ? LIFECYCLE_TRACK_VIDEO : LIFECYCLE_TRACK_AUDIO,
        ready ? TRACK_STARTUP_READY : TRACK_STARTUP_FAILED, false
      ));
    }).catch((err: Error): void => {
      if (gen === this.currentRoomGeneration) this.tasks.startup.pending(gen)?.finish(false, err);
    });
  }

  private buildRoomCallbacks(params: MeetingJoinParams, gen: number): NativeRoomCallbacks {
    let firstConnection: boolean = true;
    const startupMicRevision: number = this.micRequestRevision;
    return {
      onConnectionState: (connState: number, reason: number, message: string): void => {
        if (gen !== this.currentRoomGeneration) return;
        if (connState === KernelConnectionState.CONNECTED) {
          const startup: boolean = firstConnection;
          const recovered: boolean = !startup && this.state.reconnecting;
          if (!startup && !recovered) return;
          let transition: SessionLifecycleTransitionSummary | null = null;
          try {
            if (this.lifecycleDriver !== null) {
              const next: number = this.nativeRoomConnectGen + 1;
              transition = recovered ? this.lifecycleDriver.onReconnected(gen, next) :
                this.lifecycleDriver.onRoomConnected(gen, next);
              if (!transition.accepted || !transition.roomPresentable) {
                this.tasks.startup.pending(gen)?.finish(false);
                return;
              }
              this.nativeRoomConnectGen = next;
              if (startup) {
                if (!params.initialMicOn) this.markMediaPreparation(gen, false, false);
                if (!params.initialCameraOn) this.markMediaPreparation(gen, true, false);
                this.armStartupTimeout(gen);
              }
            }
          } catch (err) {
            this.tasks.startup.pending(gen)?.finish(false, err as Error);
            return;
          }
          firstConnection = false;
          this.retirePreviousRoomKeys();
          this.state.connected = true;
          this.state.reconnecting = false;
          this.state.reconnectAttempt = 0;
          this.state.errorBanner = '';
          if (this.meetingStartedAtMs <= 0) {
            this.meetingStartedAtMs = Date.now();
          }
          this.refreshHostAndSidFromNativeRoom();

          this.applyCurrentViewportMediaPlan(true);
          this.recorder.rebindRoom(this.roomHandle);
          this.applyAllParticipantsHardwareAudioToRoom();
          if (!recovered && this.frameTraceMode !== FrameTraceModeUi.OFF && this.roomHandle > 0) {
            try {
              const ftRc: number = KernelNativeBridge.roomSetFrameTraceConfig(
                this.roomHandle,
                this.buildNativeFrameTraceConfig()
              );
              if (ftRc !== 0) {
                CohavoraLogger.warn(LOG_TAG, 'connectedApplyFrameTrace', `rc=${ftRc}`);
              }
            } catch (err) {
              CohavoraLogger.warn(LOG_TAG, 'connectedApplyFrameTrace', err as Object);
            }
          }
          if (transition !== null) this.consumeLifecycle(gen, transition);
          if (startup && params.initialMicOn) {
            const applied = this.applyMicrophoneIntent(startupMicRevision === this.micRequestRevision, true, 'restore');
            const revision: number = this.micRequestRevision;
            this.observeMediaApplication(gen, startup, false, applied, revision);
          }
          if (startup && params.initialCameraOn) {
            this.observeMediaApplication(gen, true, true, this.applyCameraIntent(true, false, 'startup'));
          }
          if (this.settings.copilotAutoCaptions && !this.autoCaptionTriggeredForJoin && !this.state.e2eeEnabled) {
            this.autoCaptionTriggeredForJoin = true;
            const autoLang: 'zh' | 'en' =
              (this.settings.appLanguage === AppLanguage.ZH_CN || this.settings.appLanguage === AppLanguage.ZH_TW)
                ? 'zh'
                : 'en';
            this.setCaptionsEnabled(true, autoLang).catch((capErr: Object) => {
              CohavoraLogger.warn(LOG_TAG, 'autoEnableCaptionsOnConnect', capErr);
            });
          }
        } else if (connState === KernelConnectionState.RECONNECTING) {
          if (firstConnection || this.state.reconnecting) return;
          if (this.lifecycleDriver !== null) {
            try {
              const transition = this.lifecycleDriver.onReconnecting(gen);
              if (!transition.accepted) return;
              this.consumeLifecycle(gen, transition);
            } catch (err) {
              this.tasks.startup.pending(gen)?.finish(false, err as Error);
              return;
            }
          }
          this.state.connected = false;
          this.state.reconnecting = true;
          this.state.reconnectAttempt += 1;
          this.invalidateQosSamples();
          this.suspendLocalMedia(gen);
        } else if (connState === KernelConnectionState.FAILED || connState === KernelConnectionState.DISCONNECTED) {
          this.failRoomStartup(gen);
          this.tasks.startup.pending(gen)?.finish(false);
          this.state.connected = false;
          this.state.reconnecting = false;
          this.clearBurstRoomSync();
          this.invalidateQosSamples();
          const classified: MeetingDisconnectReason = MeetingDisconnectNotice.classify(reason, message);
          const notice: string = MeetingDisconnectNotice.format(classified, message);
          if (classified !== MeetingDisconnectReason.USER_LEFT) {
            this.state.errorBanner = notice;
            this.crashEvidenceStore.record('room_disconnect', notice, `reason=${reason}, msg=${message}`);
            if (this.disconnectNoticeListener !== null) {
              this.disconnectNoticeListener(classified, notice);
            }
          }
        }
        if (gen !== this.currentRoomGeneration) return;
        this.notifyState('', connState === KernelConnectionState.FAILED || connState === KernelConnectionState.DISCONNECTED);
      },

      onParticipantEvent: (
        eventType: number,
        participantIdentity: string,
        participantName: string,
        _metadata: string,
        participantKind?: number,
        isSip?: boolean,
        participantSid?: string
      ): void => {
        if (gen !== this.currentRoomGeneration || !participantIdentity || participantIdentity === this.state.localIdentity) return;
        const previousSid = this.roster.sid(participantIdentity);
        if (eventType === 0) {
          const sid: string = participantSid ?? '';
          if (previousSid !== undefined && previousSid !== sid) {
            this.removeRemoteParticipant(participantIdentity);
          }
          this.roster.join(participantIdentity, sid);
          const resolvedSip: boolean =
            isSip === true || participantKind === KernelNativeBridge.PARTICIPANT_KIND_SIP;
          const activeHost: string =
            this.trustedHostIdentity.length > 0 ? this.trustedHostIdentity : params.hostIdentity;
          this.upsertRemoteParticipant(participantIdentity, participantName, activeHost, resolvedSip);
          this.applyParticipantHardwareAudioToRoom(participantIdentity);
        } else if (eventType === 1) {
          if (previousSid === undefined || previousSid !== (participantSid ?? '')) return;
          this.removeRemoteParticipant(participantIdentity);
        }
        this.scheduleBurstRoomSync(gen, true, true);
      },

      onTrackEvent: (
        eventType: number,
        participantIdentity: string,
        trackSid: string,
        source: number,
        kind: number,
        muted: boolean,
        _streamId: string,
        participantSid: string
      ): void => {
        if (gen !== this.currentRoomGeneration || !this.roster.accepts(participantIdentity, participantSid)) return;
        if (eventType === 0 && kind === KernelTrackKind.AUDIO) {
          this.applyParticipantHardwareAudioToRoom(participantIdentity);
        }
        if (this.applyRemoteTrackEvent(eventType, participantIdentity, trackSid, source, kind, muted, participantSid)) {
          this.scheduleBurstRoomSync(gen, false, true);
        }
      },

      onRemoteVoiceActivity: (identity: string, trackSid: string, speaking: boolean, sid: string): void => {
        this.updateRemoteVoice(gen, identity, sid, trackSid, speaking);
      },

      onDataPacket: (senderIdentity: string, topic: string, payload: ArrayBuffer,
        _reliable: boolean, origin: KernelSenderOrigin, participantSid: string): void => {
        if (gen !== this.currentRoomGeneration) return;
        if (origin === KernelSenderOrigin.REMOTE) {
          if (!this.roster.accepts(senderIdentity, participantSid)) return;
        } else if (origin !== KernelSenderOrigin.SERVER || senderIdentity || participantSid ||
          (topic !== 'system' && topic.trim().length !== 0)) return;
        if ((topic === TOPIC_ANNOTATION_V2 || topic === TOPIC_MODERATION || topic === TOPIC_REMOTE_CONTROL_V2) &&
          (origin !== KernelSenderOrigin.REMOTE || senderIdentity.length === 0)) return;
        if (topic === TOPIC_ANNOTATION_V2) {
          this.annotationBus.handleRemotePacket(
            senderIdentity,
            payload,
            topic
          );
        } else if (topic === TOPIC_CONTROL || topic === 'system') {
          const fromServer: boolean = origin === KernelSenderOrigin.SERVER && senderIdentity.length === 0;
          if (topic === 'system' && !fromServer) return;
          if (topic === TOPIC_CONTROL && (origin !== KernelSenderOrigin.REMOTE || senderIdentity.length === 0)) return;
          const bytes: Uint8Array = new Uint8Array(payload);
          if (topic === 'system' && fromServer) {
            const notifyEv: DecodedNotifyMeetingEvent | null = MeetingModerationCodec.decodeNotifyForLocal(
              bytes,
              this.state.localIdentity
            );
            if (notifyEv !== null) {
              if (notifyEv.type === 'streamOperate' && notifyEv.matchedLocal) {
                const ctrlEv: StreamOperateEvent = {
                  operatorUserId: notifyEv.operatorUserId,
                  hasCameraOnEntry: notifyEv.hasCameraOnEntry,
                  cameraOnEntry: notifyEv.cameraOnEntry,
                  hasMicrophoneOnEntry: notifyEv.hasMicrophoneOnEntry,
                  microphoneOnEntry: notifyEv.microphoneOnEntry
                };
                this.handleControlEvent(ctrlEv, senderIdentity, true);
              } else if (notifyEv.type === 'meetingHost' && notifyEv.userId.length > 0) {
                this.handleServerMeetingHostNotify(notifyEv.userId, notifyEv.hostType);
              } else if (
                notifyEv.type === 'kickOff' &&
                notifyEv.userId === this.state.localIdentity &&
                (
                  notifyEv.reasonCode === 1 ||
                  notifyEv.reasonCode === 2 ||
                  ((!Number.isFinite(notifyEv.reasonCode) || notifyEv.reasonCode < 0) &&
                    notifyEv.reason.trim().length > 0)
                )
              ) {
                const notice: string = MeetingDisconnectNotice.format(
                  MeetingDisconnectReason.REMOVED_BY_HOST,
                  notifyEv.reason
                );
                if (this.disconnectNoticeListener !== null) {
                  this.disconnectNoticeListener(MeetingDisconnectReason.REMOVED_BY_HOST, notice);
                }
                this.leaveMeeting('removed_by_host').catch((err: Object) => {
                  CohavoraLogger.warn(LOG_TAG, 'serverKickOffLeave', err);
                });
              }
            }
            return;
          }
          const ctrlEv: StreamOperateEvent | null = MeetingModerationCodec.decodeStreamOperate(
            bytes,
            this.state.localIdentity
          );
          if (ctrlEv !== null) {
            this.handleControlEvent(ctrlEv, senderIdentity, fromServer);
          } else if (topic === TOPIC_CONTROL && senderIdentity.length > 0 && senderIdentity !== this.state.localIdentity) {
            const text: string = this.decoder.decodeToString(bytes);
            const handVal: boolean | null = MeetingModerationCodec.decodeHandControl(text);
            if (handVal !== null) {
              let changed: boolean = false;
              for (let i: number = 0; i < this.state.participants.length; i++) {
                if (this.state.participants[i].identity === senderIdentity) {
                  if (this.state.participants[i].handRaised !== handVal) {
                    this.state.participants[i].handRaised = handVal;
                    changed = true;
                  }
                }
              }
              if (changed) {
                this.notifyState();
              }
            }
          }
        } else if (topic === TOPIC_MODERATION) {
          const text: string = this.decoder.decodeToString(new Uint8Array(payload));
          const packet: ModerationPacket | null = MeetingModerationCodec.decode(text);
          if (packet !== null) {
            this.handleModerationPacket(packet, senderIdentity);
          }
        } else if (topic === TOPIC_REMOTE_CONTROL_V2) {
          if (this.remoteControlSession !== null) {
            this.remoteControlSession.onRemoteControlPacket(senderIdentity, payload);
          }
        } else if (topic.trim().length === 0) {
          const bytes: Uint8Array = new Uint8Array(payload);
          if (bytes.byteLength > 0 && bytes[0] !== 0x7b) {
            const ctrlEv: StreamOperateEvent | null = MeetingModerationCodec.decodeStreamOperate(
              bytes,
              this.state.localIdentity
            );
            if (ctrlEv !== null) {
              const server: boolean = origin === KernelSenderOrigin.SERVER && senderIdentity.length === 0;
              if (server || (origin === KernelSenderOrigin.REMOTE && senderIdentity.length > 0)) {
                this.handleControlEvent(ctrlEv, senderIdentity, server);
              }
              return;
            }
          }
          const text: string = this.decoder.decodeToString(bytes);
          this.handleIncomingChatText(senderIdentity, text, participantSid);
        } else if (
          topic === TOPIC_CHAT ||
          topic === 'lk.chat'
        ) {
          const text: string = this.decoder.decodeToString(new Uint8Array(payload));
          this.handleIncomingChatText(senderIdentity, text, participantSid);
        }
      },

      onTextStream: (senderIdentity: string, topic: string, _streamId: string, text: string, participantSid: string): void => {
        if (gen !== this.currentRoomGeneration || !this.roster.accepts(senderIdentity, participantSid)) return;
        if (
          topic === TOPIC_CHAT ||
          topic === 'lk.chat' ||
          topic.length === 0
        ) {
          this.handleIncomingChatText(senderIdentity, text, participantSid);
        } else if (topic === TOPIC_ANNOTATION_V2) {
          this.annotationBus.handleRemotePacket(
            senderIdentity,
            this.toArrayBuffer(this.encoder.encodeInto(text)),
            topic
          );
        }
      },

      onRemoteAudioFrame: (
        participantIdentity: string,
        trackSid: string,
        pcm: Int16Array,
        sampleRate: number,
        channels: number,
        participantSid: string
      ): void => {
        if (gen !== this.currentRoomGeneration || !this.roster.acceptsAudio(participantIdentity, participantSid, trackSid)) return;
        if (this.offlineSpeech.isRunning() && pcm.byteLength > 0) {
          const copyBuf: ArrayBuffer = new ArrayBuffer(pcm.byteLength);
          new Uint8Array(copyBuf).set(
            new Uint8Array(pcm.buffer, pcm.byteOffset, pcm.byteLength)
          );
          this.offlineSpeech.offerPcm(participantIdentity, trackSid, copyBuf, sampleRate, channels);
        }
      },

      onTranscriptionSegment: (
        speakerIdentity: string,
        segmentId: string,
        text: string,
        sourceText: string,
        language: string,
        startTimeMs: number,
        isFinal: boolean,
        isTranslated: boolean,
        speakerSid?: string
      ): void => {
        if (gen !== this.currentRoomGeneration) return;
        const cleanSpeaker: string = speakerSid ? speakerIdentity : speakerIdentity.trim();
        const isLocal: boolean = speakerSid !== '' && cleanSpeaker.length > 0 && cleanSpeaker === this.state.localIdentity;
        if (speakerSid && !isLocal && !this.roster.accepts(cleanSpeaker, speakerSid)) return;
        // Don't attribute an unbound caption to a later participant with the same name.
        const speakerName: string = speakerSid === '' ? cleanSpeaker : this.resolveParticipantName(cleanSpeaker);
        this.transcriptAggregator.ingestSegment(
          cleanSpeaker,
          speakerName,
          segmentId,
          text,
          sourceText,
          language,
          startTimeMs,
          isFinal,
          isTranslated,
          isLocal,
          speakerSid
        );
      },

      onWhiteboardProjection: (proj: NativeWhiteboardProjection): void => {
        if (gen !== this.currentRoomGeneration) return;
        const json: string = proj.snapshotJson;
        if (json.length > 0 && json === this.lastParsedWbSnapshotJson && this.lastParsedWbScene !== null) {
          this.whiteboardScene = {
            boardId: proj.documentId.length > 0 ? proj.documentId : this.lastParsedWbScene.boardId,
            activePageId: proj.activePageId.length > 0 ? proj.activePageId : this.lastParsedWbScene.activePageId,
            pages: this.lastParsedWbScene.pages,
            revision: proj.sequence,
            connectedToKernel: true,
            state: proj.state,
            canEdit: proj.canEdit,
            canAdmin: proj.canAdmin,
            locked: proj.locked,
            writersOpen: proj.writersOpen,
            authorityIdentity: proj.authorityIdentity
          };
        } else {
          const parsed: WhiteboardScene = WhiteboardSnapshotParser.parseWithProjection(proj, this.state.meetingId);
          this.lastParsedWbSnapshotJson = json;
          this.lastParsedWbScene = parsed;
          this.whiteboardScene = parsed;
        }
        this.notifyWhiteboard(proj);
      },

      onE2eeStateChanged: (_participantIdentity: string, _trackSid: string, state: number): void => {
        if (gen !== this.currentRoomGeneration) return;
        this.state.e2eeStatusText = this.mapE2eeStateText(state);
        this.state.e2eeRecoveryNeeded = state >= 2 && state <= 5;
        let epochChanged: boolean = state === 6;
        if (this.roomHandle > 0) {
          try {
            const st: NativeE2eeStatus = KernelNativeBridge.roomE2eeGetStatus(this.roomHandle);
            if (this.lastE2eeKeyEpoch >= 0 && st.keyEpoch !== this.lastE2eeKeyEpoch) {
              epochChanged = true;
            }
            this.lastE2eeKeyEpoch = st.keyEpoch;
          } catch (err) {
            CohavoraLogger.warn(LOG_TAG, 'onE2eeStateChangedGetStatus', err as Object);
          }
        }
        if (epochChanged) {
          this.handleEncryptionRevisionChanged();
        }
        this.notifyState();
      },

      onConnectionQualityChanged: (participantIdentity: string, quality: number): void => {
        if (gen !== this.currentRoomGeneration) return;
        let changed: boolean = false;
        for (let i: number = 0; i < this.state.participants.length; i++) {
          if (this.state.participants[i].identity === participantIdentity) {
            const nextQuality = this.mapQualityTier(quality);
            if (this.state.participants[i].quality !== nextQuality) {
              this.state.participants[i].quality = nextQuality;
              changed = true;
            }
            break;
          }
        }
        if (changed) {
          this.scheduleBurstRoomSync(gen, false, false);
        }
      },

      onSipDtmf: (_participantIdentity: string, _code: number, _digit: string): void => {
        if (gen !== this.currentRoomGeneration) return;
        this.notifyState();
      }
    };
  }
  private syncMicSpeechPcmCallback(): void {
    this.syncRemoteAudioPcmDemand();
    if (this.micCaptureHandle <= 0) {
      return;
    }
    try {
      if (this.speechEngine.isRunning() || this.voiceInputPcmTap !== null) {
        const gen = this.currentRoomGeneration;
        const capture = this.micCaptureHandle;
        KernelNativeBridge.micCaptureSetPcm16kCallback(capture, (pcm16kMono: ArrayBuffer): void => {
          if (gen !== this.currentRoomGeneration || capture !== this.micCaptureHandle) return;
          if (this.speechEngine.isRunning()) {
            this.speechEngine.pushPcm16Frame(pcm16kMono);
          }
          if (this.voiceInputPcmTap !== null) {
            this.voiceInputPcmTap(pcm16kMono);
          }
        });
      } else {
        KernelNativeBridge.micCaptureSetPcm16kCallback(this.micCaptureHandle, null);
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'syncMicSpeechPcmCallback', err as Object);
    }
  }

  private syncRemoteAudioPcmDemand(room: number = this.roomHandle): void {
    if (room <= 0) {
      return;
    }
    try {
      const needPcm: boolean = this.offlineSpeech.isRunning();
      KernelNativeBridge.roomSetRemoteAudioPcmEnabled(room, needPcm);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'syncRemoteAudioPcmDemand', CohavoraLogger.formatSafeError(err as Object));
    }
  }
  private async ensureMicPublished(): Promise<void> {
    if (this.roomHandle <= 0 || this.micTrackSid.length > 0) {
      return;
    }
    const targetRoom: number = this.roomHandle;
    const expectedGen: number = this.currentRoomGeneration;
    const cfg: NativeAudioSourceConfig = {
      sampleRate: 48000,
      channels: 1,
      frameDurationMs: 20
    };
    const srcHandle: number = KernelNativeBridge.audioSourceCreate(cfg);
    if (srcHandle <= 0) throw new Error('Microphone source unavailable');
    this.micRoomHandle = targetRoom;
    this.audioSourceHandle = srcHandle;
    KernelNativeBridge.audioSourceMuteOnReconnect(srcHandle);
    this.ensureMediaEffectsRuntimeBound();
    this.mediaEffectsController.bindAudioSource(srcHandle, true);

    const micCfg: NativeMicCaptureConfig = {
      sampleRate: 48000,
      channels: 1,
      initialMuted: true,
      enableHardware3A: this.resolveDesiredHardware3A()
    };
    const micHandle: number = KernelNativeBridge.micCaptureCreate(
      micCfg, srcHandle, (_stateCode: number, _detailCode: number): void => {}
    );
    this.micCaptureHandle = micHandle;
    if (micHandle <= 0 || !KernelNativeBridge.micCaptureStart(micHandle)) {
      throw new Error('Microphone capture unavailable');
    }

    const pubOpts: NativePublishAudioOptions = {
      name: 'microphone',
      source: KernelTrackSource.MICROPHONE,
      dtx: true,
      red: true
    };
    const confirmedSid: string = await KernelNativeBridge.roomPublishAudioTrackConfirmed(targetRoom, srcHandle, pubOpts);
    if (expectedGen !== this.currentRoomGeneration || this.roomHandle !== targetRoom ||
      this.audioSourceHandle !== srcHandle || this.micCaptureHandle !== micHandle || confirmedSid.length === 0) {
      // stopMicrophonePublish already cancelled the pending source through
      // KernelNativeBridge, which unpublishes its late SID. Never retire a newer source here.
      throw new Error('Microphone publish invalidated before confirmation');
    }
    this.micTrackSid = confirmedSid;

    if (this.micCaptureHandle > 0) {
      if (this.recorder.isRecording() && this.recorder.getHandle() > 0) {
        try {
          KernelNativeBridge.micCaptureAttachRecorder(this.micCaptureHandle, this.recorder.getHandle());
        } catch (err) {
          CohavoraLogger.warn(LOG_TAG, 'micPublishAttachRecorder', err as Object);
        }
      }
      if (this.offlineSpeech.isRunning() && this.offlineSpeech.getHandle() > 0) {
        try {
          KernelNativeBridge.micCaptureAttachOfflineAsr(
            this.micCaptureHandle,
            this.offlineSpeech.getHandle(),
            '',
            String(this.speechMicEpoch)
          );
        } catch (err) {
          CohavoraLogger.warn(LOG_TAG, 'micPublishAttachOfflineAsr', err as Object);
        }
      }
      this.syncMicSpeechPcmCallback();
      this.startMicLevelPolling();
    }
  }

  private stopMicrophonePublish(room: number = this.roomHandle): void {
    if (room > 0 && this.micRoomHandle > 0 && room !== this.micRoomHandle) return;
    const owner = this.micRoomHandle > 0 ? this.micRoomHandle : room;
    this.micRoomHandle = 0;
    const mic = this.micCaptureHandle;
    const source = this.audioSourceHandle;
    const sid = this.micTrackSid;
    this.micCaptureHandle = 0;
    this.audioSourceHandle = 0;
    this.micTrackSid = '';
    const cleanup = new MeetingRetirement();
    cleanup.release('micLevel', () => this.stopMicLevelPolling());
    if (mic > 0) {
      cleanup.release('pcm', () => KernelNativeBridge.micCaptureSetPcm16kCallback(mic, null));
      cleanup.release('asr', () => KernelNativeBridge.micCaptureAttachOfflineAsr(mic, 0, '', ''));
      cleanup.release('recorder', () => KernelNativeBridge.micCaptureAttachRecorder(mic, 0));
      cleanup.release('stop', () => KernelNativeBridge.micCaptureStop(mic));
      cleanup.release('destroy', () => KernelNativeBridge.micCaptureDestroy(mic));
    }
    if (source > 0) cleanup.release('unbind', () => this.mediaEffectsController.unbindAudioSource());
    cleanup.releaseTrack('mic', owner, source, sid.length > 0 ? sid : `pending_audio:${source}`,
      KernelNativeBridge.roomUnpublishTrack, KernelNativeBridge.audioSourceDestroy);
    if (cleanup.failed.length > 0) CohavoraLogger.warn(LOG_TAG, 'stopMicrophonePublish', cleanup.failed.join(','));
  }

  private refreshHostAndSidFromNativeRoom(): void {
    if (this.roomHandle <= 0) {
      return;
    }
    try {
      const sid: string = KernelNativeBridge.roomGetSid(this.roomHandle).trim();
      if (sid.length > 0) {
        this.activeRoomSid = sid;
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'refreshRoomSid', err as Object);
    }
    try {
      const rawMeta: string = KernelNativeBridge.roomGetMetadata(this.roomHandle);
      const authority: RoomAuthorityInfo = MeetingModerationCodec.parseRoomAuthority(rawMeta);
      const metaHost: string = authority.effectiveHostUserId.length > 0
        ? authority.effectiveHostUserId
        : OpenMeetingJsonParsers.parseHostUserIdFromRoomMetadata(rawMeta);
      const metaCoHosts: Array<string> = authority.valid
        ? authority.coHostUserIds
        : OpenMeetingJsonParsers.parseCoHostUserIdsFromRoomMetadata(rawMeta);
      let changed: boolean = false;
      if (metaHost.length > 0 && metaHost !== this.trustedHostIdentity) {
        this.trustedHostIdentity = metaHost;
        this.state.hostIdentity = metaHost;
        changed = true;
      }
      const nextCoHosts: Array<string> = metaCoHosts.filter((id: string) => id !== this.effectiveHostIdentity());
      if (
        nextCoHosts.length !== this.currentCoHostIdentities.length ||
        nextCoHosts.some((id: string, idx: number) => id !== this.currentCoHostIdentities[idx])
      ) {
        this.currentCoHostIdentities = nextCoHosts;
        changed = true;
      }
      if (authority.valid && this.state.canParticipantsShareScreen !== authority.canParticipantsShareScreen) {
        this.state.canParticipantsShareScreen = authority.canParticipantsShareScreen;
        changed = true;
      }
      if (changed) {
        this.applyResolvedRolesToState();
        this.notifyState();
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'refreshRoomMetadataHost', err as Object);
    }
    if (this.state.connected) {
      this.ensureWhiteboardConfigured();
      this.ensureDanmakuPollConfigured();
    }
  }

  private ensureWhiteboardConfigured(): void {
    if (this.roomHandle <= 0 || !this.state.connected) {
      return;
    }
    const roomSid: string = this.activeRoomSid.length > 0
      ? this.activeRoomSid
      : (() => {
          try {
            const fetched: string = KernelNativeBridge.roomGetSid(this.roomHandle).trim();
            if (fetched.length > 0) {
              this.activeRoomSid = fetched;
            }
            return fetched;
          } catch (err) {
            CohavoraLogger.warn(LOG_TAG, 'wbConfigFetchRoomSid', err as Object);
            return '';
          }
        })();
    const localId: string = this.state.localIdentity.trim();
    const authId: string = this.trustedHostIdentity.trim();
    const boardId: string = this.state.meetingId.trim();
    if (roomSid.length === 0 || localId.length === 0 || authId.length === 0 || boardId.length === 0) {
      return;
    }
    if (this.whiteboardHandle > 0) {
      if (this.configuredWbAuthority === authId) {
        return;
      }
      if (KernelNativeBridge.whiteboardUpdateAuthority(this.whiteboardHandle, authId)) {
        this.configuredWbAuthority = authId;
        return;
      }
      const oldWb: number = this.whiteboardHandle;
      this.whiteboardHandle = 0;
      this.whiteboardEditTarget = null;
      this.configuredWbAuthority = '';
      try {
        KernelNativeBridge.whiteboardDestroy(oldWb);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'wbConfigDestroyOldBoard', err as Object);
      }
    }
    const handle: number = KernelNativeBridge.whiteboardCreate(
      this.roomHandle,
      boardId,
      localId,
      authId,
      roomSid
    );
    if (handle > 0) {
      this.whiteboardHandle = handle;
      this.configuredWbAuthority = authId;
    }
  }

  private pushChatMessage(msg: ChatMessage): void {
    this.roster.rememberMessage(msg);
    this.state.chatMessages.push(msg);
    this.state.chatMessages.sort((a: ChatMessage, b: ChatMessage): number => a.displayOrder - b.displayOrder);
    if (this.state.chatMessages.length > CHAT_HISTORY_LIMIT) {
      const evicted = this.state.chatMessages.splice(0, this.state.chatMessages.length - CHAT_HISTORY_LIMIT);
      for (const old of evicted) {
        this.roster.forgetMessage(old);
        this.chatTransferSession?.forget(old);
      }
    }
    this.markChatMutated();
  }

  private handleIncomingChatText(senderIdentity: string, text: string, participantSid: string): void {
    if (!this.roster.accepts(senderIdentity, participantSid)) return;
    const parsed: NativeChatParsedPacket | null = BusinessNativeBridge.chatParsePacket(
      text,
      this.state.localIdentity
    );
    if (parsed?.kind === 7) return;
    const senderName: string = this.resolveParticipantName(senderIdentity);
    if (parsed !== null) {
      if (parsed.kind === 2) {
        const actor = this.makeParticipantKey(senderIdentity);
        if (actor === null) return;
        const recallKey: string = parsed.messageId.trim();
        const attSeqPrefix: string = 'attachment-seq/';
        const isAttSeq: boolean = recallKey.startsWith(attSeqPrefix);
        let parsedAttSeq: number = -1;
        if (isAttSeq) {
          const seqNum: number = Number(recallKey.substring(attSeqPrefix.length));
          if (Number.isSafeInteger(seqNum) && seqNum > 0 && recallKey === attSeqPrefix + seqNum.toString()) {
            parsedAttSeq = seqNum;
          }
        }
        const scopedCandidateId: string = (!isAttSeq && recallKey.length > 0 && senderIdentity.length > 0)
          ? BusinessNativeBridge.chatFormatRemoteUiId(senderIdentity, recallKey, 0, 0)
          : '';
        let selected: ChatMessage | null = null;
        for (let i: number = 0; i < this.state.chatMessages.length; i++) {
          const entry: ChatMessage = this.state.chatMessages[i];
          let matches: boolean = false;
          if (isAttSeq) {
            matches = parsedAttSeq > 0 && entry.attachment !== null && entry.wireSeq === parsedAttSeq;
          } else if (recallKey.length > 0 && entry.attachment === null) {
            matches =
              entry.messageId === recallKey ||
              (scopedCandidateId.length > 0 && entry.messageId === scopedCandidateId) ||
              (entry.wireMessageId !== undefined && entry.wireMessageId === recallKey);
          }
          if (!matches || entry.recalled === true || !this.roster.ownsMessage(entry, actor) ||
            (entry.isPrivate === true) !== parsed.isPrivate ||
            (parsed.isPrivate && entry.recipientIdentity !== parsed.toIdentity)) {
            continue;
          }
          if (!BusinessNativeBridge.chatCanRemoteRecall(senderIdentity, entry.isLocal, entry.senderIdentity)) {
            continue;
          }
          // The legacy wire format has only a sender-scoped attachment
          // sequence. Ambiguous rows cannot be safely recalled.
          if (selected !== null) return;
          selected = entry;
        }
        if (parsedAttSeq > 0 && this.chatTransferSession !== null && (selected !== null ||
          BusinessNativeBridge.chatCanRemoteRecall(senderIdentity, false, actor.identity))) {
          selected = this.chatTransferSession.resolveInboundRecall(
            actor, parsedAttSeq, parsed.isPrivate ? parsed.toIdentity : '', selected);
        }
        if (selected !== null) {
          this.recallEntry(selected);
          this.markChatMutated();
          this.notifyState();
        }
        return;
      }
      if (parsed.kind >= 3 && parsed.kind <= 6) {
        const sender = this.makeParticipantKey(senderIdentity);
        if (sender !== null) this.chatTransferSession?.receive(sender, senderName, parsed, text);
        return;
      }
      const wireMsgId: string = parsed.messageId.trim();
      const nowMs: number = Date.now();
      const pKey = this.makeParticipantKey(senderIdentity);
      if (wireMsgId.length > 0 && this.chatTextDedupHandle > 0) {
        if (pKey === null) return;
        const admitted: boolean = BusinessNativeBridge.chatTextDedupTryAdmit(
          this.chatTextDedupHandle,
          this.chatCoordinatorSessionCounter,
          pKey.nativeRoomGeneration,
          pKey.incarnation,
          this.chatEncryptionRevision,
          this.activeRoomSid,
          senderIdentity,
          wireMsgId,
          nowMs
        );
        if (!admitted) {
          return;
        }
      }
      const uiMsgId: string = BusinessNativeBridge.chatFormatRemoteUiId(
        senderIdentity,
        wireMsgId,
        parsed.seq,
        ++this.chatRemoteUiCounter
      );
      this.pushChatMessage({
        messageId: uiMsgId,
        senderIdentity: senderIdentity,
        senderName: senderName,
        text: parsed.text,
        timestampMs: nowMs,
        isLocal: senderIdentity === this.state.localIdentity,
        attachment: null,
        displayOrder: ++this.chatDisplayOrderCounter,
        wireMessageId: wireMsgId,
        wireSeq: parsed.seq,
        isPrivate: parsed.isPrivate,
        recipientIdentity: parsed.toIdentity,
        recalled: false
      });
      this.notifyState();
      return;
    }

    const rec: Record<string, Object> | null = JsonFieldReader.parseRecord(text);
    const bodyText: string = rec !== null ? JsonFieldReader.str(rec, 'message', text) : text;
    const recSenderName: string = rec !== null
      ? JsonFieldReader.str(rec, 'senderName', senderName)
      : senderName;
    const rawWireId: string = rec !== null ? JsonFieldReader.str(rec, 'id', '').trim() : '';
    const nowMs: number = Date.now();
    const pKey = this.makeParticipantKey(senderIdentity);
    if (rawWireId.length > 0 && this.chatTextDedupHandle > 0) {
      if (pKey === null) return;
      const admitted: boolean = BusinessNativeBridge.chatTextDedupTryAdmit(
        this.chatTextDedupHandle,
        this.chatCoordinatorSessionCounter,
        pKey.nativeRoomGeneration,
        pKey.incarnation,
        this.chatEncryptionRevision,
        this.activeRoomSid,
        senderIdentity,
        rawWireId,
        nowMs
      );
      if (!admitted) {
        return;
      }
    }
    const uiMsgId: string = BusinessNativeBridge.chatFormatRemoteUiId(
      senderIdentity,
      rawWireId,
      0,
      ++this.chatRemoteUiCounter
    );
    const ts: number = rec !== null ? JsonFieldReader.num(rec, 'timestamp', nowMs) : nowMs;

    this.pushChatMessage({
      messageId: uiMsgId,
      senderIdentity: senderIdentity,
      senderName: recSenderName,
      text: bodyText,
      timestampMs: ts,
      isLocal: senderIdentity === this.state.localIdentity,
      attachment: null,
      displayOrder: ++this.chatDisplayOrderCounter,
      wireMessageId: rawWireId,
      recalled: false
    });
    this.notifyState();
  }

  private stopOutboundPump(): void {
    this.tasks.stopOutbound();
  }

  private nativeParticipantGeneration(): number {
    if (this.roomHandle <= 0) return 0;
    try {
      return KernelNativeBridge.roomGetSessionGeneration(this.roomHandle);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'connectedParticipantGeneration', err as Object);
      return 0;
    }
  }

  private retirePreviousRoomKeys(): void {
    const generation = this.nativeParticipantGeneration();
    for (const key of this.roster.retireOtherGenerations(generation)) {
      this.chatTransferSession?.cancelParticipantTransfers(key);
    }
  }

  private makeParticipantKey(identity: string): NativeParticipantIdentityKey | null {
    const generation = this.nativeParticipantGeneration();
    const previous = this.roster.current(identity);
    const key = this.roster.key(identity, generation);
    if (previous !== null && previous !== key) this.chatTransferSession?.cancelParticipantTransfers(previous);
    return key;
  }

  private collectRemoteIdentities(): Array<string> {
    const out: Array<string> = [];
    for (let i: number = 0; i < this.state.participants.length; i++) {
      const p: ParticipantUiState = this.state.participants[i];
      if (!p.isLocal && p.identity.length > 0) {
        out.push(p.identity);
      }
    }
    return out;
  }

  private isPlaceholderParticipantName(name: string): boolean {
    const cleaned: string = name.trim();
    return cleaned.length === 0 || cleaned.toLowerCase() === 'participant-name';
  }

  private resolveEffectiveRemoteName(identity: string, rawName: string): string {
    if (rawName.trim() !== identity && !this.isPlaceholderParticipantName(rawName)) {
      return rawName.trim();
    }
    if (this.participantNameResolver !== null && identity.length > 0) {
      const resolved: string = this.participantNameResolver(identity).trim();
      if (!this.isPlaceholderParticipantName(resolved)) {
        return resolved;
      }
    }
    return identity;
  }

  private resolveParticipantName(identity: string): string {
    for (let i: number = 0; i < this.state.participants.length; i++) {
      if (this.state.participants[i].identity === identity) {
        return this.resolveEffectiveRemoteName(identity, this.state.participants[i].displayName);
      }
    }
    return this.resolveEffectiveRemoteName(identity, '');
  }

  private effectiveHostIdentity(): string {
    return this.trustedHostIdentity.length > 0 ? this.trustedHostIdentity : this.state.hostIdentity;
  }

  private resolveParticipantRoleForIdentity(identity: string): ParticipantRole {
    const clean: string = identity.trim();
    if (clean.length === 0) {
      return ParticipantRole.ATTENDEE;
    }
    const hostId: string = this.effectiveHostIdentity();
    if (hostId.length > 0 && clean === hostId) {
      return ParticipantRole.HOST;
    }
    if (this.currentCoHostIdentities.indexOf(clean) >= 0) {
      return ParticipantRole.CO_HOST;
    }
    return ParticipantRole.ATTENDEE;
  }

  private applyResolvedRolesToState(): void {
    this.state.localRole = this.resolveParticipantRoleForIdentity(this.state.localIdentity);
    for (let i: number = 0; i < this.state.participants.length; i++) {
      const p: ParticipantUiState = this.state.participants[i];
      p.role = this.resolveParticipantRoleForIdentity(p.identity);
    }
  }

  private handleServerMeetingHostNotify(userId: string, hostType: string): void {
    const cleanUid: string = userId.trim();
    if (cleanUid.length === 0) {
      return;
    }
    if (hostType === 'host') {
      this.updateMeetingHost(this.state.meetingId, cleanUid);
      return;
    }
    if (hostType === 'coHost') {
      if (cleanUid !== this.effectiveHostIdentity() && this.currentCoHostIdentities.indexOf(cleanUid) < 0) {
        this.currentCoHostIdentities.push(cleanUid);
        this.applyResolvedRolesToState();
        this.notifyState();
      }
      return;
    }
    if (hostType === 'cancelCoHost') {
      const idx: number = this.currentCoHostIdentities.indexOf(cleanUid);
      if (idx >= 0) {
        this.currentCoHostIdentities.splice(idx, 1);
        this.applyResolvedRolesToState();
        this.notifyState();
      }
    }
  }

  private handleControlEvent(ev: StreamOperateEvent, sender: string, fromServer: boolean = false): void {
    const allowed: boolean = MeetingModerationCodec.authorizeAction(
      fromServer,
      sender,
      ev.operatorUserId,
      this.state.localIdentity,
      this.effectiveHostIdentity(),
      this.currentCoHostIdentities,
      MOD_ACTION_STREAM_OPERATE
    );
    if (!allowed) return;
    const notSelf: boolean = ev.operatorUserId !== this.state.localIdentity;
    const notices: Array<string> = [];
    if (ev.hasMicrophoneOnEntry) {
      this.state.allMutedByHost = !ev.microphoneOnEntry;
      if (!ev.microphoneOnEntry) {
        const wasMicOn: boolean = this.state.micEnabled;
        this.toggleMicrophone(true, true).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'controlMuteMic', err);
        });
        if (wasMicOn && notSelf) {
          notices.push(AppStrings.get('media_mod_host_muted_mic'));
        }
      } else if (!this.state.micEnabled && notSelf) {
        notices.push(AppStrings.get('media_mod_host_requested_mic'));
      }
    }
    if (ev.hasCameraOnEntry) {
      if (!ev.cameraOnEntry) {
        const wasCamOn: boolean = this.state.cameraEnabled;
        this.toggleCamera(true, true).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'controlDisableCamera', err);
        });
        if (wasCamOn && notSelf) {
          notices.push(AppStrings.get('media_mod_host_disabled_cam'));
        }
      } else if (!this.state.cameraEnabled && notSelf) {
        notices.push(AppStrings.get('media_mod_host_requested_cam'));
      }
    }
    if (notices.length > 0) {
      this.notifyState(notices.join(' '));
    } else {
      this.notifyState();
    }
  }

  private handleModerationPacket(packet: ModerationPacket, sender: string): void {
    const cleanSender: string = sender.trim();
    if (cleanSender.length === 0) return;
    const claimedSender: string = packet.senderIdentity.trim();
    if (claimedSender.length > 0 && claimedSender !== cleanSender) return;
    const activeHost: string = this.effectiveHostIdentity();
    if (packet.command === ModerationCommandType.MUTE_ALL) {
      if (!MeetingModerationCodec.authorizeAction(
        false, cleanSender, claimedSender, '__room__', activeHost, this.currentCoHostIdentities, MOD_ACTION_UNMUTE_ALL
      )) return;
      this.state.allMutedByHost = true;
      const localAffected: boolean = MeetingModerationCodec.authorizeAction(
        false, cleanSender, claimedSender, this.state.localIdentity, activeHost, this.currentCoHostIdentities, MOD_ACTION_MUTE_ALL
      );
      if (localAffected) {
        this.toggleMicrophone(true, true).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'moderationMuteAll', err);
        });
      }
    } else if (packet.command === ModerationCommandType.UNMUTE_ALL) {
      if (!MeetingModerationCodec.authorizeAction(
        false, cleanSender, claimedSender, this.state.localIdentity, activeHost, this.currentCoHostIdentities, MOD_ACTION_UNMUTE_ALL
      )) return;
      this.state.allMutedByHost = false;
    } else if (
      packet.command === ModerationCommandType.MUTE_PARTICIPANT &&
      packet.targetIdentity === this.state.localIdentity
    ) {
      if (!MeetingModerationCodec.authorizeAction(
        false, cleanSender, claimedSender, this.state.localIdentity, activeHost, this.currentCoHostIdentities, MOD_ACTION_MUTE_PARTICIPANT
      )) return;
      this.toggleMicrophone(true, true).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'moderationMuteSelf', err);
      });
    } else if (packet.command === ModerationCommandType.SPOTLIGHT) {
      if (!MeetingModerationCodec.authorizeAction(
        false, cleanSender, claimedSender, packet.targetIdentity, activeHost, this.currentCoHostIdentities, MOD_ACTION_SPOTLIGHT
      )) return;
      this.state.spotlightParticipantId = packet.targetIdentity;
    } else if (packet.command === ModerationCommandType.LOWER_HAND) {
      const target: string = packet.targetIdentity.trim();
      if (!MeetingModerationCodec.authorizeAction(
        false, cleanSender, claimedSender, target, activeHost, this.currentCoHostIdentities, MOD_ACTION_LOWER_HAND
      )) {
        return;
      }
      if (target.length === 0) {
        if (MeetingModerationCodec.authorizeAction(
          false, cleanSender, claimedSender, this.state.localIdentity, activeHost, this.currentCoHostIdentities, MOD_ACTION_LOWER_HAND
        )) {
          this.state.handRaised = false;
        }
        for (let i: number = 0; i < this.state.participants.length; i++) {
          const p: ParticipantUiState = this.state.participants[i];
          if (MeetingModerationCodec.authorizeAction(
            false, cleanSender, claimedSender, p.identity, activeHost, this.currentCoHostIdentities, MOD_ACTION_LOWER_HAND
          )) {
            p.handRaised = false;
          }
        }
      } else {
        if (target === this.state.localIdentity) {
          this.state.handRaised = false;
        }
        for (let i: number = 0; i < this.state.participants.length; i++) {
          const p: ParticipantUiState = this.state.participants[i];
          if (p.identity === target) {
            p.handRaised = false;
          }
        }
      }
    } else if (packet.command === ModerationCommandType.RAISE_HAND) {
      for (let i: number = 0; i < this.state.participants.length; i++) {
        if (this.state.participants[i].identity === cleanSender) {
          this.state.participants[i].handRaised = packet.valueBool;
        }
      }
    } else if (
      packet.command === ModerationCommandType.REMOVE_PARTICIPANT &&
      packet.targetIdentity === this.state.localIdentity
    ) {
      if (!MeetingModerationCodec.authorizeAction(
        false, cleanSender, claimedSender, this.state.localIdentity, activeHost, this.currentCoHostIdentities, MOD_ACTION_REMOVE_PARTICIPANT
      )) return;
      const notice: string = MeetingDisconnectNotice.format(MeetingDisconnectReason.REMOVED_BY_HOST, '');
      if (this.disconnectNoticeListener !== null) {
        this.disconnectNoticeListener(MeetingDisconnectReason.REMOVED_BY_HOST, notice);
      }
      this.leaveMeeting('removed_by_host').catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'moderationLeaveRemoved', err);
      });
      return;
    } else if (packet.command === ModerationCommandType.END_MEETING_FOR_ALL) {
      if (!MeetingModerationCodec.authorizeAction(
        false, cleanSender, claimedSender, '', activeHost, this.currentCoHostIdentities, MOD_ACTION_END_MEETING_FOR_ALL
      )) return;
      const notice: string = MeetingDisconnectNotice.format(MeetingDisconnectReason.HOST_ENDED, '');
      if (this.disconnectNoticeListener !== null) {
        this.disconnectNoticeListener(MeetingDisconnectReason.HOST_ENDED, notice);
      }
      this.leaveMeeting('host_ended').catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'moderationLeaveHostEnded', err);
      });
      return;
    }
    this.notifyState();
  }

  private upsertRemoteParticipant(
    identity: string,
    displayName: string,
    hostIdentity: string,
    isSip: boolean = false
  ): void {
    const nativeName: boolean = displayName.trim() !== identity && !this.isPlaceholderParticipantName(displayName);
    const role = identity === hostIdentity ? ParticipantRole.HOST : this.resolveParticipantRoleForIdentity(identity);
    this.roster.upsert(this.state, identity, this.resolveEffectiveRemoteName(identity, displayName), nativeName, role, isSip);
  }

  private removeRemoteParticipant(identity: string): void {
    const ownedShare = this.state.activeShareParticipantId === identity;
    const speaking = this.state.participants.some((p: ParticipantUiState): boolean =>
      p.identity === identity && p.isSpeaking);
    const key = this.roster.leave(this.state, identity);
    if (ownedShare) {
      this.annotationBus.setActiveShareScope('', '');
      this.syncRemoteControlShareTarget();
    }
    if (key !== null) this.chatTransferSession?.cancelParticipantTransfers(key);
    if (speaking) this.notifyAudioLevel(identity, 0, false);
  }

  private updateRemoteVoice(gen: number, identity: string, sid: string, trackSid: string, speaking: boolean): void {
    if (gen !== this.currentRoomGeneration) return;
    const member = this.roster.applyVoice(this.state, identity, sid, trackSid, speaking,
      (): void => this.updateRemoteVoice(gen, identity, sid, trackSid, false));
    if (member === null) return;
    this.notifyAudioLevel(identity, member.audioLevel, member.isSpeaking);
    this.scheduleBurstRoomSync(gen, false, false);
  }

  private applyRemoteTrackEvent(
    eventType: number, identity: string, trackSid: string, source: number, kind: number, muted: boolean,
    participantSid: string
  ): boolean {
    const owner = this.state.activeShareParticipantId;
    const sid = this.state.activeShareTrackSid;
    const member = kind === KernelTrackKind.AUDIO
      ? this.state.participants.find((p: ParticipantUiState): boolean => p.identity === identity) : undefined;
    const speaking = member?.isSpeaking;
    const changed = this.roster.applyTrack(this.state, eventType, identity, trackSid, source, kind, muted, participantSid);
    if (speaking && !member?.isSpeaking) this.notifyAudioLevel(identity, 0, false);
    if (owner !== this.state.activeShareParticipantId || sid !== this.state.activeShareTrackSid) {
      this.annotationBus.setActiveShareScope(this.state.activeShareParticipantId, this.state.activeShareTrackSid);
      this.syncRemoteControlShareTarget();
    }
    return changed;
  }

  private updateLocalParticipantFlags(): void {
    for (let i: number = 0; i < this.state.participants.length; i++) {
      const p: ParticipantUiState = this.state.participants[i];
      if (p.isLocal) {
        p.micMuted = !this.state.micEnabled;
        p.cameraEnabled = this.state.cameraEnabled;
        p.cameraTrackSid = this.state.cameraEnabled ? this.cameraCapturer.getPublishedTrackSid() : '';
        p.screenShareEnabled = this.state.screenShareEnabled;
        p.screenShareTrackSid = this.state.screenShareEnabled ? this.screenShareManager.getPublishedTrackSid() : '';
        break;
      }
    }
  }

  private findLocalDisplayName(): string {
    for (let i: number = 0; i < this.state.participants.length; i++) {
      if (this.state.participants[i].isLocal) {
        return this.state.participants[i].displayName;
      }
    }
    return this.state.localIdentity;
  }

  private toArrayBuffer(bytes: Uint8Array): ArrayBuffer {
    const out: ArrayBuffer = new ArrayBuffer(bytes.byteLength);
    new Uint8Array(out).set(bytes);
    return out;
  }

  private startMicLevelPolling(): void {
    this.tasks.startMicLevel(() => this.updateLocalAudioLevelFromNative());
  }

  private stopMicLevelPolling(): void {
    this.tasks.stopMicLevel();
  }

  private updateLocalAudioLevelFromNative(): void {
    let level: number = 0;
    if (this.state.micEnabled && this.micCaptureHandle > 0) {
      try {
        const raw: number = KernelNativeBridge.micCaptureGetAudioLevel(this.micCaptureHandle);
        level = Math.min(1.0, Math.max(0.0, raw));
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'micCaptureGetAudioLevel', err as Object);
        level = 0;
      }
    }
    const speaking: boolean = this.state.micEnabled && level >= 0.04;
    let levelChanged: boolean = false;
    let speakingChanged: boolean = false;
    let localId: string = '';
    for (let i: number = 0; i < this.state.participants.length; i++) {
      const p: ParticipantUiState = this.state.participants[i];
      if (p.isLocal) {
        localId = p.identity;
        if (Math.abs(p.audioLevel - level) >= 0.03) {
          p.audioLevel = level;
          levelChanged = true;
        }
        if (p.isSpeaking !== speaking) {
          p.isSpeaking = speaking;
          speakingChanged = true;
        }
        break;
      }
    }
    if (levelChanged || speakingChanged) {
      this.notifyAudioLevel(localId, level, speaking);
    }
    if (speakingChanged) {
      this.notifyState();
    }
  }

  private mapQualityTier(raw: number): TileQuality {
    if (raw === 0) {
      return TileQuality.EXCELLENT;
    }
    if (raw === 1) {
      return TileQuality.GOOD;
    }
    if (raw === 2) {
      return TileQuality.POOR;
    }
    return TileQuality.LOST;
  }

  private startQosPolling(): void {
    const room = this.roomHandle;
    this.tasks.startQos((): boolean => room > 0 && room === this.roomHandle &&
      this.state.connected && !this.state.reconnecting, () => {
      const expired = this.qosTracker.expireLatest();
      if (expired !== null) this.publishQosSample(expired);
    }, async (current: () => boolean): Promise<void> => {
      try {
        const snap = await this.qosTracker.sampleRoom(room, current);
        if (snap === null || !current()) return;
        if (this.state.connected && (this.whiteboardHandle <= 0 || this.trustedHostIdentity.length === 0)) {
          this.refreshHostAndSidFromNativeRoom();
        }
        this.publishQosSample(snap);
        if (!current()) return;
        if (
          this.state.recordingStatus.phase === RecordingPhase.RECORDING ||
          this.state.recordingStatus.phase === RecordingPhase.PAUSED
        ) {
          this.state.recordingStatus = this.recorder.getStatus();
          if (this.state.recordingStatus.outputPath.length > 0) {
            this.lastRecordingPath = this.state.recordingStatus.outputPath;
          }
          this.notifyState();
        }
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'qosPollSampleRoom', err as Object);
      }
    });
  }

  private stopQosPolling(): void {
    this.tasks.stopQos();
  }

  private invalidateQosSamples(): void {
    this.tasks.invalidateQos();
    this.qosTracker.reset();
    this.publishQosSample(this.qosTracker.getLatest());
  }

  private publishQosSample(sample: QosMetricsSnapshot): void {
    for (let i: number = 0; i < this.qosListeners.length; i++) {
      this.qosListeners[i](sample);
    }
  }

  private clearBurstRoomSync(): void {
    this.tasks.clearRoomSync();
  }

  private scheduleBurstRoomSync(gen: number, refreshHost: boolean, applyPlan: boolean): void {
    this.tasks.scheduleRoomSync(gen, refreshHost, applyPlan, (refresh: boolean, plan: boolean) => {
      if (this.roomHandle <= 0) return;
      if (refresh) this.refreshHostAndSidFromNativeRoom();
      if (plan) this.applyCurrentViewportMediaPlan();
      this.notifyState();
    });
  }

  private notifyState(notice: string = '', terminalDisconnect: boolean = false): void {
    const snapshot: MeetingUiState = cloneMeetingUiState(this.state, this.getSharedChatSnapshot());
    const listeners = terminalDisconnect ? this.stateListeners.slice() : this.stateListeners;
    for (let i: number = 0; i < listeners.length; i++) {
      listeners[i](snapshot, notice, terminalDisconnect);
    }
  }

  private notifyWhiteboard(proj?: NativeWhiteboardProjection): void {
    // A clear can retire a gesture without changing the page ID or write access.
    // Ordinary peer edits keep both epochs and preserve the target.
    const scene: WhiteboardScene = this.whiteboardScene;
    const target = this.whiteboardEditTarget;
    if (!proj || !scene.connectedToKernel || !scene.canEdit || scene.state !== 1 ||
      scene.boardId.length === 0 || scene.activePageId.length === 0 ||
      !scene.pages.some((page: WhiteboardPage): boolean => page.pageId === scene.activePageId)) {
      this.whiteboardEditTarget = null;
    } else if (!target || target.roomGeneration !== this.currentRoomGeneration ||
      target.boardId !== scene.boardId || target.pageId !== scene.activePageId ||
      target.activePageEpoch !== proj.activePageEpoch || target.interactionEpoch !== proj.interactionEpoch) {
      this.whiteboardEditTarget = {
        roomGeneration: this.currentRoomGeneration,
        boardId: scene.boardId,
        pageId: scene.activePageId,
        activePageEpoch: proj.activePageEpoch,
        interactionEpoch: proj.interactionEpoch
      };
    }
    for (let i: number = 0; i < this.whiteboardListeners.length; i++) {
      this.whiteboardListeners[i](this.whiteboardScene);
    }
  }
}
