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
  NativeAttachmentStep,
  NativeAttachmentStepListResult,
  NativeAudioSourceConfig,
  NativeChatParsedPacket,
  NativeConnectOptions,
  NativeE2eeRatchetResult,
  NativeE2eeStatus,
  NativeFrameTraceConfig,
  NativeMicCaptureConfig,
  NativeOutboundEnqueueResult,
  NativeOutboundPollResult,
  NativeOutboundResumeResult,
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
  SessionLifecycleEventType,
  SessionLifecyclePhase,
  SessionLifecycleSnapshot,
  TileQuality,
  TranscriptSegment,
  UserSettings,
  VideoCodecPreference,
  VideoEncoderMode,
  VideoQualityPreset,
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
import {
  MEDIA_INTERRUPT_AUDIO_FOCUS_TRANSIENT,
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

export type MeetingStateListener = (state: MeetingUiState, moderationNotice?: string) => void;
export type WhiteboardSceneListener = (scene: WhiteboardScene) => void;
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
  private readonly cameraCapturer: OhosCameraCapturer;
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
  private nativeRoomConnectGen: number = 0;
  private remoteControlSession: NativeRemoteControlSession | null = null;
  private remoteControlViewVisible: boolean = false;
  private remoteControlForeground: boolean = true;
  private chatTransferSession: ChatTransferSession | null = null;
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
  private micCaptureHandle: number = 0;
  private micEnsurePromise: Promise<void> | null = null;
  private micToggleChain: Promise<void> = Promise.resolve();
  private camToggleChain: Promise<void> = Promise.resolve();
  private micLevelTimerId: number = -1;
  private readonly qosRoomsInFlight: Set<number> = new Set<number>();
  private qosPollTimerId: number = -1;
  private qosSampleEpoch: number = 0;
  private frameTraceMode: FrameTraceModeUi = FrameTraceModeUi.OFF;
  private frameTraceEnablePacketTrailer: boolean = false;
  private frameTraceSampleIntervalMs: number = 0;
  private frameTraceDiagnosticDurationMs: number = 0;
  private frameTraceMaxBytesPerSec: number = 0;
  private frameTraceSfuStripVerified: boolean = false;
  private frameTraceTargetTrackSids: Array<string> = [];
  private outboundPumpTimerId: number = -1;
  private outboundPumping: boolean = false;
  private chatSeq: number = 0;
  private chatTextDedupHandle: number = 0;
  private chatCoordinatorSessionCounter: number = 0;
  private chatDisplayOrderCounter: number = 0;
  private chatRemoteUiCounter: number = 0;
  private chatEncryptionRevision: number = 0;
  private lastE2eeKeyEpoch: number = -1;
  private currentRoomGeneration: number = 0;
  private meetingStartedAtMs: number = 0;
  private lastRecordingPath: string = '';
  private speechMode: MeetingSpeechMode = MeetingSpeechMode.OFF;
  private speechStatusText: string = '';
  private speechSegmentSeq: number = 1;
  private speechMicEpoch: number = 1;
  private autoCaptionTriggeredForJoin: boolean = false;
  private voiceInputPcmTap: ((pcm16kMono: ArrayBuffer) => void) | null = null;
  private activeRoomTranslationOverride: RoomAgentTranslationConfig | null | undefined = undefined;
  private captionAgentCredRequester: (
    (meetingId: string, forceTakeover: boolean, targetLanguage: string) => Promise<Record<string, Object> | null>
  ) | null = null;
  private readonly directoryNamedParticipants: Set<string> = new Set<string>();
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
  private participantIncarnationCounter: number = 1;
  private participantIncarnations: Map<string, NativeParticipantIdentityKey> = new Map<string, NativeParticipantIdentityKey>();
  private participantSids: Map<string, string> = new Map<string, string>();
  private burstSyncTimerId: number = -1;
  private burstSyncNeedsHostRefresh: boolean = false;
  private burstSyncNeedsPlan: boolean = false;

  private settings: UserSettings = createDefaultUserSettings();
  private resolvedChatApiKey: string = '';
  private resolvedSpeechApiKey: string = '';
  private resolvedTranslationApiKey: string = '';
  private state: MeetingUiState = createInitialMeetingUiState();
  private whiteboardScene: WhiteboardScene = createEmptyWhiteboardScene();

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
      this.state.screenShareEnabled = false;
      this.state.screenSharePaused = false;
      this.state.screenShareCapturedContentVisible = true;
      if (this.state.activeShareParticipantId === this.state.localIdentity) {
        this.state.activeShareParticipantId = '';
        this.state.activeShareTrackSid = '';
        this.annotationBus.setActiveShareScope('', '');
      }
      this.state.errorBanner = AppStrings.get('error_share_capture');
      this.updateLocalParticipantFlags();
      this.notifyState();
    });
    this.screenShareManager.onStateChanged = (): void => {
      this.state.screenSharePaused = this.screenShareManager.isPaused();
      this.state.screenShareCapturedContentVisible = this.screenShareManager.isCapturedContentVisible();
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
      if (this.state.captionSettings.enabled && !this.speechEngine.isRunning() && !this.offlineSpeech.isRunning()) {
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
        if (this.settingsPreviewFrontCamera !== frontCamera) {
          this.switchSettingsPreviewCameraInternal(frontCamera);
        }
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
    const key: NativeParticipantIdentityKey = this.makeParticipantKey(cleanId);
    const gen: number = key.nativeRoomGeneration > 0 ? key.nativeRoomGeneration : 1;
    const inc: number = key.incarnation > 0 ? key.incarnation : 1;
    return {
      generation: gen,
      incarnation: inc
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

  private cleanupCancelledJoinControllers(): void {
    if (this.roomHandle <= 0 && this.state.meetingId.length === 0) {
      this.audioRouteController.stop();
      this.audioFocusController.stop();
      this.networkMonitor.stop();
    }
  }

  public async joinMeeting(params: MeetingJoinParams): Promise<boolean> {
    await this.leaveMeeting('rejoin');
    this.currentRoomGeneration += 1;
    const gen: number = this.currentRoomGeneration;
    this.meetingStartedAtMs = Date.now();
    this.lastRecordingPath = '';

    KernelNativeBridge.ensureRuntimeInitialized();
    const e2eeAvail: boolean = KernelNativeBridge.e2eeBackendAvailable();
    if (params.e2eeEnabled && (!e2eeAvail || params.e2eePassphrase.trim().length === 0)) {
      throw new Error(AppStrings.get('error_encrypted_join'));
    }
    this.networkMonitor.start();
    await this.audioFocusController.start({
      onPlayoutPaused: (paused: boolean) => {
        if (this.roomHandle > 0) {
          this.audioRouteController.setAudioOutputMuted(this.roomHandle, paused);
        }
      },
      onCaptureInterrupted: (interrupted: boolean) => {
        let shouldMuteCapture: boolean = interrupted || !this.state.micEnabled;
        if (this.mediaIntentDriver !== null) {
          try {
            const tr = interrupted
              ? this.mediaIntentDriver.onSystemInterrupt(
                  this.currentRoomGeneration,
                  MEDIA_INTERRUPT_AUDIO_FOCUS_TRANSIENT,
                  false
                )
              : this.mediaIntentDriver.onSystemResume(
                  this.currentRoomGeneration,
                  MEDIA_INTERRUPT_AUDIO_FOCUS_TRANSIENT
                );
            if (!interrupted) {
              shouldMuteCapture = !(tr.snapshot.micEffective && tr.snapshot.micAutoResumePermitted && this.state.micEnabled);
            } else {
              shouldMuteCapture = !tr.snapshot.micEffective;
            }
          } catch (intentErr) {
            CohavoraLogger.debug(LOG_TAG, 'mediaIntentInterrupt', CohavoraLogger.formatSafeError(intentErr as Object));
          }
        }
        if (this.micCaptureHandle > 0) {
          try {
            KernelNativeBridge.micCaptureSetMuted(this.micCaptureHandle, shouldMuteCapture);
          } catch (err) {
            CohavoraLogger.warn(LOG_TAG, 'micCaptureMuteOnInterrupt', err as Object);
          }
        }
      },
      onDuckChanged: (_ducked: boolean) => {}
    });
    if (gen !== this.currentRoomGeneration) {
      this.cleanupCancelledJoinControllers();
      return false;
    }
    await this.audioRouteController.start(this.settings.speakerDefaultOn);
    if (gen !== this.currentRoomGeneration) {
      this.cleanupCancelledJoinControllers();
      return false;
    }

    const driver: NativeSessionLifecycleDriver = new NativeSessionLifecycleDriver();
    this.lifecycleDriver = driver;
    this.nativeRoomConnectGen = 0;
    try {
      driver.beginSession({
        sessionGeneration: gen,
        startupMode: STARTUP_MODE_PER_TRACK_INDEPENDENT,
        reconnectPolicy: RECONNECT_POLICY_PRESERVE_INTENT,
        audioRequirement: params.initialMicOn ? TRACK_REQ_OPTIONAL : TRACK_REQ_NOT_REQUESTED,
        videoRequirement: params.initialCameraOn ? TRACK_REQ_OPTIONAL : TRACK_REQ_NOT_REQUESTED,
        encryptionRequired: params.e2eeEnabled
      });
    } catch (_lcErr) {
      driver.dispatch(
        SessionLifecycleEventType.START_CONNECT,
        0,
        '',
        this.networkMonitor.getCurrentPathKind()
      );
    }
    try {
      const intentDriver: NativeMediaIntentDriver = new NativeMediaIntentDriver();
      intentDriver.beginSession(
        gen,
        RECONNECT_POLICY_PRESERVE_INTENT,
        params.initialMicOn,
        params.initialCameraOn,
        this.settings.preferFrontCamera ? 'front' : 'back'
      );
      this.mediaIntentDriver = intentDriver;
    } catch (miErr) {
      CohavoraLogger.debug(LOG_TAG, 'mediaIntentBeginSession', CohavoraLogger.formatSafeError(miErr as Object));
      this.mediaIntentDriver = null;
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
      micEnabled: params.initialMicOn,
      cameraEnabled: params.initialCameraOn,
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
          micMuted: !params.initialMicOn,
          cameraEnabled: params.initialCameraOn,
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
          this.notifyState();
        }
      });
      this.chatTransferSession = new ChatTransferSession();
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
      this.participantIncarnations.clear();
      this.directoryNamedParticipants.clear();
      this.participantSids.clear();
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
        connectTimeoutMs: 12000,
        enablePacketTrailer: this.frameTraceEnablePacketTrailer,
        videoBudget: initialBudget.videoBudget,
        defaultGridPageSize: initialBudget.defaultGridPageSize,
        sidebarLimit: initialBudget.sidebarLimit
      };
      KernelNativeBridge.roomConnectAsync(room, connectOpts);
      this.startQosPolling();
      return true;
    } catch (err) {
      await this.leaveMeeting('join_failed');
      throw err as Error;
    }
  }

  public async leaveMeeting(reason: string = 'user_left'): Promise<void> {
    if (
      this.preLeaveTranscriptHook !== null &&
      this.state.meetingId.length > 0 &&
      (this.state.transcripts.length > 0 || this.state.chatMessages.length > 0)
    ) {
      try {
        this.preLeaveTranscriptHook(cloneMeetingUiState(this.state));
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'preLeaveTranscriptHook', err as Object);
      }
    }
    this.autoCaptionTriggeredForJoin = false;
    this.currentRoomGeneration += 1;
    this.meetingStartedAtMs = 0;
    const preStopPath: string = this.recorder.getStatus().outputPath;
    if (preStopPath.length > 0) {
      this.lastRecordingPath = preStopPath;
    }
    this.viewportVisibleIdentities = [];
    this.viewportStageMeasured = false;
    this.stopQosPolling();
    this.stopOutboundPump();
    this.stopMicLevelPolling();
    if (this.micCaptureHandle > 0) {
      try { KernelNativeBridge.micCaptureSetPcm16kCallback(this.micCaptureHandle, null); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'leaveMicClearPcmCb', err as Object); }
      try { KernelNativeBridge.micCaptureAttachOfflineAsr(this.micCaptureHandle, 0, '', ''); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'leaveMicDetachAsr', err as Object); }
      try { KernelNativeBridge.micCaptureAttachRecorder(this.micCaptureHandle, 0); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'leaveMicDetachRecorder', err as Object); }
    }
    this.offlineSpeech.stop();
    this.syncRemoteAudioPcmDemand();
    this.captionAgentController.stop();
    this.standaloneTranslationQueue.stop();
    this.speechMode = MeetingSpeechMode.OFF;
    this.speechStatusText = '';
    await this.speechEngine.stop();
    this.state.connected = false;
    this.recorder.stop();
    await this.screenShareManager.stopScreenShare(this.roomHandle);
    await this.stopAllSettingsCameraPreviews();
    this.detachLocalCameraEffectsSource();
    await this.cameraCapturer.stopCapture(this.roomHandle);
    await this.stopMicrophonePublish();

    this.danmakuPollController.retire();
    this.mediaEffectsController.retire();
    this.configuredDanmakuPollSid = '';

    if (this.chatTextDedupHandle > 0) {
      const dedupH: number = this.chatTextDedupHandle;
      this.chatTextDedupHandle = 0;
      try {
        BusinessNativeBridge.chatTextDedupClear(dedupH);
        BusinessNativeBridge.chatTextDedupDestroy(dedupH);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'leaveDestroyChatDedup', err as Object);
      }
    }
    this.chatDisplayOrderCounter = 0;
    this.chatRemoteUiCounter = 0;
    this.chatEncryptionRevision = 0;
    this.lastE2eeKeyEpoch = -1;

    if (this.chatTransferSession !== null) {
      this.chatTransferSession.destroy();
      this.chatTransferSession = null;
    }

    this.clearBurstRoomSync();
    if (this.whiteboardHandle > 0) {
      const wb: number = this.whiteboardHandle;
      this.whiteboardHandle = 0;
      try {
        KernelNativeBridge.whiteboardDestroy(wb);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'leaveWhiteboardDestroy', err as Object);
      }
    }

    if (this.remoteControlSession !== null) {
      this.remoteControlSession.close();
      this.remoteControlSession = null;
    }

    if (this.roomHandle > 0) {
      const r: number = this.roomHandle;
      this.roomHandle = 0;
      this.lastAppliedViewportPlanKey = '';
      try {
        KernelNativeBridge.roomE2eeZeroSharedKey(r);
      } catch (zErr) {
        CohavoraLogger.warn(LOG_TAG, 'leaveRoomE2eeZeroKey', zErr as Object);
      }
      try {
        KernelNativeBridge.roomDisconnect(r);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'leaveRoomDisconnect', err as Object);
      }
      try {
        KernelNativeBridge.roomDestroy(r);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'leaveRoomDestroy', err as Object);
      }
    }
    this.state.e2eeStatusText = '';
    this.state.e2eeRecoveryNeeded = false;

    if (this.lifecycleDriver !== null) {
      try {
        this.lifecycleDriver.onCancelOrLeave(this.currentRoomGeneration);
        this.lifecycleDriver.completeTeardown(this.currentRoomGeneration);
      } catch (_lcLeaveErr) {
        this.lifecycleDriver.dispatch(SessionLifecycleEventType.LEAVE, 0, reason);
      }
      this.lifecycleDriver.close();
      this.lifecycleDriver = null;
    }
    if (this.mediaIntentDriver !== null) {
      try {
        this.mediaIntentDriver.endSession(this.currentRoomGeneration);
      } catch (_miEndErr) {
      }
      this.mediaIntentDriver.close();
      this.mediaIntentDriver = null;
    }
    this.whiteboardViewportActive = false;

    this.audioFocusController.stop();
    this.audioRouteController.stop();
    this.networkMonitor.stop();
    this.annotationBus.reset();
    this.transcriptAggregator.clear();
    this.qosTracker.reset();
    this.lastParsedWbSnapshotJson = '';
    this.lastParsedWbScene = null;
    this.whiteboardScene = createEmptyWhiteboardScene();
    this.trustedHostIdentity = '';
    this.currentCoHostIdentities = [];
    this.configuredWbAuthority = '';
    this.activeRoomSid = '';

    this.directoryNamedParticipants.clear();
    this.state = createInitialMeetingUiState();
    this.markChatMutated();
    this.notifyState();
  }

  public async toggleMicrophone(micPermissionGranted: boolean = true, closeOnly: boolean = false): Promise<MediaIntentOutcome> {
    const requestedGeneration: number = this.currentRoomGeneration;
    let resultOutcome: MediaIntentOutcome = {
      allowed: false,
      effectiveValue: this.state.micEnabled,
      reasonCode: 0,
      reasonMessage: '',
      requiresPermissionPrompt: false
    };
    const nextRun: Promise<void> = this.micToggleChain.then(async (): Promise<void> => {
      if (requestedGeneration !== this.currentRoomGeneration) return;
      if (
        this.roomHandle > 0 &&
        this.state.connected &&
        this.micTrackSid.length > 0 &&
        !this.micTrackSid.startsWith('pending_')
      ) {
        const resolvedMicSid: string = KernelNativeBridge.roomResolveLocalTrackSid(
          this.roomHandle,
          this.micTrackSid
        );
        if (resolvedMicSid.length === 0) {
          this.micTrackSid = '';
          await this.stopMicrophonePublish();
          if (this.state.micEnabled) {
            this.state.micEnabled = false;
            this.audioFocusController.notifyMuteHint(true);
            this.updateLocalAudioLevelFromNative();
            this.updateLocalParticipantFlags();
            this.notifyState();
          }
        } else {
          this.micTrackSid = resolvedMicSid;
        }
      }
      if (requestedGeneration !== this.currentRoomGeneration || (closeOnly && !this.state.micEnabled)) return;
      const desired: boolean = !closeOnly && !this.state.micEnabled;
      const outcome: MediaIntentOutcome = NativeMediaIntentDriver.evaluate(
        MediaIntentAction.TOGGLE_MICROPHONE,
        desired,
        micPermissionGranted,
        true,
        this.state.connected,
        this.state.activeShareParticipantId,
        this.state.localIdentity
      );
      if (!outcome.allowed) {
        if (!micPermissionGranted && this.mediaIntentDriver !== null) {
          try {
            this.mediaIntentDriver.onPermissionDenied(this.currentRoomGeneration, false);
          } catch (_miPermErr) {
          }
        }
        this.state.errorBanner = outcome.reasonMessage;
        this.notifyState();
        resultOutcome = outcome;
        return;
      }
      if (this.mediaIntentDriver !== null) {
        try {
          this.mediaIntentDriver.setUserMicDesired(this.currentRoomGeneration, outcome.effectiveValue);
        } catch (_miMicErr) {
        }
      }

      if (outcome.effectiveValue) {
        const gen: number = this.currentRoomGeneration;
        const room: number = this.roomHandle;
        try {
          await this.ensureMicPublished();
          if (
            gen !== this.currentRoomGeneration ||
            this.roomHandle !== room ||
            this.roomHandle <= 0 ||
            this.micTrackSid.length === 0
          ) {
            throw new Error('Microphone track publish was not confirmed for active room');
          }
          let muteRc: number = await KernelNativeBridge.roomSetTrackMutedAsync(
            this.roomHandle,
            this.micTrackSid,
            false
          );
          if (muteRc === 15) {
            this.micTrackSid = '';
            await this.stopMicrophonePublish();
            if (gen !== this.currentRoomGeneration || this.roomHandle !== room || !this.state.connected) {
              throw new Error('Room invalidated while recovering unpublished microphone track');
            }
            await this.ensureMicPublished();
            if (
              gen !== this.currentRoomGeneration ||
              this.roomHandle !== room ||
              this.roomHandle <= 0 ||
              this.micTrackSid.length === 0
            ) {
              throw new Error('Microphone track republish was not confirmed for active room');
            }
            muteRc = await KernelNativeBridge.roomSetTrackMutedAsync(
              this.roomHandle,
              this.micTrackSid,
              false
            );
          }
          if (muteRc !== 0) {
            throw new Error(`Microphone track unmute rejected: status=${muteRc}`);
          }
        } catch (err) {
          CohavoraLogger.warn(LOG_TAG, 'toggleMicrophonePublish', err as Object);
          await this.stopMicrophonePublish();
          const errMsg: string = AppStrings.get('media_mic_publish_failed');
          if (gen === this.currentRoomGeneration) {
            this.state.micEnabled = false;
            this.audioFocusController.notifyMuteHint(true);
            this.updateLocalAudioLevelFromNative();
            this.updateLocalParticipantFlags();
            this.state.errorBanner = errMsg;
            this.notifyState();
          }
          resultOutcome = {
            allowed: false,
            effectiveValue: false,
            reasonCode: outcome.reasonCode !== 0 ? outcome.reasonCode : -1,
            reasonMessage: errMsg,
            requiresPermissionPrompt: false
          };
          return;
        }
        if (this.micCaptureHandle > 0) {
          try { KernelNativeBridge.micCaptureSetMuted(this.micCaptureHandle, false); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'micUnmuteCapture', err as Object); }
        }
        this.audioFocusController.notifyMuteHint(false);
      } else {
        if (this.roomHandle > 0 && this.micTrackSid.length > 0) {
          try {
            const muteOffRc: number = await KernelNativeBridge.roomSetTrackMutedAsync(
              this.roomHandle,
              this.micTrackSid,
              true
            );
            if (muteOffRc === 15 && requestedGeneration === this.currentRoomGeneration) {
              this.micTrackSid = '';
              await this.stopMicrophonePublish();
            }
          } catch (err) {
            CohavoraLogger.warn(LOG_TAG, 'micMuteTrackAsync', err as Object);
          }
        }
        if (requestedGeneration !== this.currentRoomGeneration) {
          return;
        }
        if (this.micCaptureHandle > 0) {
          try { KernelNativeBridge.micCaptureSetMuted(this.micCaptureHandle, true); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'micMuteCapture', err as Object); }
        }
        this.audioFocusController.notifyMuteHint(true);
      }

      if (requestedGeneration !== this.currentRoomGeneration) {
        return;
      }
      this.state.micEnabled = outcome.effectiveValue;
      if (!outcome.effectiveValue) {
        this.updateLocalAudioLevelFromNative();
      }
      this.updateLocalParticipantFlags();
      this.notifyState();
      resultOutcome = outcome;
    });
    this.micToggleChain = nextRun.catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'micToggleChain', err);
    });
    await nextRun;
    return resultOutcome;
  }

  public async toggleCamera(cameraPermissionGranted: boolean = true, closeOnly: boolean = false): Promise<MediaIntentOutcome> {
    const requestedGeneration: number = this.currentRoomGeneration;
    let resultOutcome: MediaIntentOutcome = {
      allowed: false,
      effectiveValue: this.state.cameraEnabled,
      reasonCode: 0,
      reasonMessage: '',
      requiresPermissionPrompt: false
    };
    const nextRun: Promise<void> = this.camToggleChain.then(async (): Promise<void> => {
      if (requestedGeneration !== this.currentRoomGeneration) return;
      if (
        this.roomHandle > 0 &&
        this.state.connected &&
        (this.state.cameraEnabled || this.cameraCapturer.isActive())
      ) {
        const currentCamSid: string = this.cameraCapturer.getPublishedTrackSid();
        const resolvedCamSid: string = (currentCamSid.length > 0 && !currentCamSid.startsWith('pending_'))
          ? KernelNativeBridge.roomResolveLocalTrackSid(this.roomHandle, currentCamSid)
          : currentCamSid;
        if (resolvedCamSid.length === 0) {
          this.detachLocalCameraEffectsSource();
          this.cameraCapturer.clearPublishedTrackSid();
          await this.cameraCapturer.stopCapture(0);
          if (this.state.cameraEnabled) {
            this.state.cameraEnabled = false;
            this.state.frontCamera = this.cameraCapturer.isFrontCamera();
            this.updateLocalParticipantFlags();
            this.notifyState();
          }
        } else if (!resolvedCamSid.startsWith('pending_')) {
          this.cameraCapturer.updatePublishedTrackSid(resolvedCamSid);
        }
      }
      if (requestedGeneration !== this.currentRoomGeneration || (closeOnly && !this.state.cameraEnabled)) return;
      const desired: boolean = !closeOnly && !this.state.cameraEnabled;
      const outcome: MediaIntentOutcome = NativeMediaIntentDriver.evaluate(
        MediaIntentAction.TOGGLE_CAMERA,
        desired,
        cameraPermissionGranted,
        this.cameraCapturer.hasHardwareCamera() || !desired,
        this.state.connected,
        this.state.activeShareParticipantId,
        this.state.localIdentity
      );
      if (!outcome.allowed) {
        if (!cameraPermissionGranted && this.mediaIntentDriver !== null) {
          try {
            this.mediaIntentDriver.onPermissionDenied(this.currentRoomGeneration, true);
          } catch (_miCamPermErr) {
          }
        }
        this.state.errorBanner = outcome.reasonMessage;
        this.notifyState();
        resultOutcome = outcome;
        return;
      }
      if (this.mediaIntentDriver !== null) {
        try {
          this.mediaIntentDriver.setUserCamDesired(
            this.currentRoomGeneration,
            outcome.effectiveValue,
            this.state.frontCamera ? 'front' : 'back'
          );
        } catch (_miCamErr) {
        }
      }

      const gen: number = this.currentRoomGeneration;
      const room: number = this.roomHandle;
      if (outcome.effectiveValue && room > 0) {
        await this.stopAllSettingsCameraPreviews();
        const videoCodec: string = resolvePublishVideoCodec(
          this.settings.videoCodecPreference,
          this.settings.videoEncoderMode,
          this.state.e2eeEnabled
        );
        try {
          await this.cameraCapturer.startCaptureAndPublish(
            room,
            this.state.frontCamera,
            this.settings.videoQuality,
            videoCodec
          );
          if (
            gen !== this.currentRoomGeneration ||
            this.roomHandle !== room ||
            !this.state.connected ||
            !this.cameraCapturer.isActive() ||
            this.cameraCapturer.getPublishedTrackSid().length === 0
          ) {
            this.detachLocalCameraEffectsSource();
            await this.cameraCapturer.stopCapture(room);
            throw new Error('Camera track publish was not confirmed for active room');
          }
          let camMuteRc: number = await KernelNativeBridge.roomSetTrackMutedAsync(
            room,
            this.cameraCapturer.getPublishedTrackSid(),
            false
          );
          if (camMuteRc === 15) {
            this.detachLocalCameraEffectsSource();
            this.cameraCapturer.clearPublishedTrackSid();
            await this.cameraCapturer.stopCapture(0);
            if (gen !== this.currentRoomGeneration || this.roomHandle !== room || !this.state.connected) {
              throw new Error('Room invalidated while recovering unpublished camera track');
            }
            await this.cameraCapturer.startCaptureAndPublish(
              room,
              this.state.frontCamera,
              this.settings.videoQuality,
              videoCodec
            );
            if (
              gen !== this.currentRoomGeneration ||
              this.roomHandle !== room ||
              !this.state.connected ||
              !this.cameraCapturer.isActive() ||
              this.cameraCapturer.getPublishedTrackSid().length === 0
            ) {
              this.detachLocalCameraEffectsSource();
              await this.cameraCapturer.stopCapture(room);
              throw new Error('Camera track republish was not confirmed for active room');
            }
            camMuteRc = await KernelNativeBridge.roomSetTrackMutedAsync(
              room,
              this.cameraCapturer.getPublishedTrackSid(),
              false
            );
          }
          if (camMuteRc !== 0) {
            throw new Error(`Camera track unmute failed (status=${camMuteRc})`);
          }
          this.attachLocalCameraEffectsSource();
        } catch (err) {
          CohavoraLogger.warn(LOG_TAG, 'toggleCameraPublish', err as Object);
          this.detachLocalCameraEffectsSource();
          await this.cameraCapturer.stopCapture(room);
          const errMsg: string = AppStrings.get('media_camera_publish_failed');
          if (gen === this.currentRoomGeneration) {
            this.state.cameraEnabled = false;
            this.state.frontCamera = this.cameraCapturer.isFrontCamera();
            this.updateLocalParticipantFlags();
            this.state.errorBanner = errMsg;
            this.notifyState();
          }
          resultOutcome = {
            allowed: false,
            effectiveValue: false,
            reasonCode: outcome.reasonCode !== 0 ? outcome.reasonCode : -1,
            reasonMessage: errMsg,
            requiresPermissionPrompt: false
          };
          return;
        }
      } else {
        this.detachLocalCameraEffectsSource();
        await this.cameraCapturer.stopCapture(room);
      }

      if (gen === this.currentRoomGeneration) {
        this.state.cameraEnabled = outcome.effectiveValue;
        this.state.frontCamera = this.cameraCapturer.isFrontCamera();
        this.updateLocalParticipantFlags();
        this.notifyState();
      }
      resultOutcome = outcome;
    });
    this.camToggleChain = nextRun.catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'camToggleChain', err);
    });
    await nextRun;
    return resultOutcome;
  }

  public async switchCamera(): Promise<void> {
    if (!this.state.cameraEnabled || this.roomHandle <= 0) {
      return;
    }
    const gen: number = this.currentRoomGeneration;
    const room: number = this.roomHandle;
    try {
      await this.cameraCapturer.switchCamera(room, (): void => this.detachLocalCameraEffectsSource());
      if (
        gen !== this.currentRoomGeneration ||
        this.roomHandle !== room ||
        !this.cameraCapturer.isActive() ||
        this.cameraCapturer.getPublishedTrackSid().length === 0
      ) {
        this.detachLocalCameraEffectsSource();
        await this.cameraCapturer.stopCapture(room);
        throw new Error('Camera switch fallback publish was not confirmed');
      }
      this.attachLocalCameraEffectsSource();
      this.state.frontCamera = this.cameraCapturer.isFrontCamera();
      this.updateLocalParticipantFlags();
      this.notifyState();
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'switchCamera', err as Object);
      this.detachLocalCameraEffectsSource();
      await this.cameraCapturer.stopCapture(room);
      if (gen === this.currentRoomGeneration) {
        this.state.cameraEnabled = false;
        this.state.frontCamera = this.cameraCapturer.isFrontCamera();
        this.updateLocalParticipantFlags();
        this.state.errorBanner = AppStrings.get('media_camera_publish_failed');
        this.notifyState();
      }
    }
  }

  public async toggleScreenShare(
    consentGranted: boolean = true,
    options: ScreenShareOptions = createDefaultScreenShareOptions()
  ): Promise<MediaIntentOutcome> {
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
      if (room !== this.roomHandle || !sid || !this.screenShareManager.isSharing()) {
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
        if (room === this.roomHandle && !this.screenShareManager.isSharing()) {
          this.state.errorBanner = outcome.reasonMessage;
          this.notifyState();
        }
        return outcome;
      }
      this.state.errorBanner = '';
      this.state.screenShareEnabled = true;
      this.state.screenSharePaused = this.screenShareManager.isPaused();
      this.state.screenShareCapturedContentVisible = this.screenShareManager.isCapturedContentVisible();
      this.state.activeShareParticipantId = this.state.localIdentity;
      this.state.activeShareTrackSid = sid;
      this.annotationBus.setActiveShareScope(this.state.localIdentity, sid);
    } else {
      await this.screenShareManager.stopScreenShare(this.roomHandle);
      this.state.screenShareEnabled = false;
      this.state.screenSharePaused = false;
      this.state.screenShareCapturedContentVisible = true;
      if (this.state.activeShareParticipantId === this.state.localIdentity) {
        this.state.activeShareParticipantId = '';
        this.state.activeShareTrackSid = '';
        this.annotationBus.setActiveShareScope('', '');
      }
    }
    this.updateLocalParticipantFlags();
    this.notifyState();
    return outcome;
  }

  public async stopScreenShare(): Promise<void> {
    if (this.state.screenShareEnabled || this.screenShareManager.isSharing()) {
      await this.screenShareManager.stopScreenShare(this.roomHandle);
      this.state.screenShareEnabled = false;
      this.state.screenSharePaused = false;
      this.state.screenShareCapturedContentVisible = true;
      if (this.state.activeShareParticipantId === this.state.localIdentity) {
        this.state.activeShareParticipantId = '';
        this.state.activeShareTrackSid = '';
        this.annotationBus.setActiveShareScope('', '');
      }
      this.updateLocalParticipantFlags();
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

  public sendChatMessage(
    text: string,
    attachment: ChatAttachmentMetadata | null = null,
    recipientIdentity: string = ''
  ): void {
    const trimmed: string = text.trim();
    if (trimmed.length === 0 && attachment === null) {
      return;
    }
    const cleanRecipient: string = recipientIdentity.trim();
    const isPrivate: boolean = cleanRecipient.length > 0;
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

    if (this.roomHandle > 0) {
      const dest: Array<string> = isPrivate ? [cleanRecipient] : [];
      if (trimmed.length > 0) {
        const textWire: string = BusinessNativeBridge.chatBuildTextJson(
          msgId,
          trimmed,
          this.chatSeq,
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
      if (attachment !== null && this.chatTransferSession !== null) {
        const peers: Array<string> = this.collectRemoteIdentities();
        const authRecipients: Array<string> = isPrivate ? [cleanRecipient] : peers;
        const captureSeq: number = this.chatSeq;
        const captureGen: number = this.currentRoomGeneration;
        this.enqueueChatAttachmentAsync(
          msg,
          msgId,
          attachment,
          captureSeq,
          cleanRecipient,
          authRecipients,
          dest,
          captureGen
        ).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'enqueueChatAttachmentAsync', err);
        });
      }
    }
  }

  private async enqueueChatAttachmentAsync(
    msg: ChatMessage,
    msgId: string,
    attachment: ChatAttachmentMetadata,
    seq: number,
    cleanRecipient: string,
    authRecipients: Array<string>,
    dest: Array<string>,
    gen: number
  ): Promise<void> {
    const session: ChatTransferSession | null = this.chatTransferSession;
    if (session === null || this.roomHandle <= 0 || gen !== this.currentRoomGeneration) {
      return;
    }
    if (session.hasPendingPrimaryCommit(msgId)) {
      return;
    }
    const enq: NativeOutboundEnqueueResult | null = await session.enqueueOutboundFileAsync(
      msgId,
      attachment,
      seq,
      cleanRecipient,
      authRecipients
    );
    if (this.roomHandle <= 0 || gen !== this.currentRoomGeneration || this.chatTransferSession !== session) {
      return;
    }
    if (enq !== null && enq.accepted) {
      if (enq.startPacketJson.length > 0) {
        KernelNativeBridge.roomPublishDataPacket(
          this.roomHandle,
          TOPIC_CHAT,
          this.toArrayBuffer(this.encoder.encodeInto(enq.startPacketJson)),
          true,
          dest
        );
      }
      this.ensureOutboundPumpStarted();
    } else {
      msg.transferFailed = true;
      this.markChatMutated();
      this.notifyState();
    }
  }

  public recallChatMessage(messageId: string): void {
    let target: ChatMessage | null = null;
    for (let i: number = 0; i < this.state.chatMessages.length; i++) {
      const item: ChatMessage = this.state.chatMessages[i];
      if (item.messageId === messageId && item.isLocal && !item.recalled) {
        item.recalled = true;
        item.text = '';
        item.attachment = null;
        target = item;
        break;
      }
    }
    if (target === null) {
      return;
    }
    this.markChatMutated();
    this.notifyState();
    if (this.roomHandle > 0) {
      const isPriv: boolean = target.isPrivate === true;
      const toId: string = target.recipientIdentity !== undefined ? target.recipientIdentity : '';
      const wireJson: string = BusinessNativeBridge.chatBuildRecallJson(messageId, isPriv, toId);
      if (wireJson.length > 0) {
        KernelNativeBridge.roomPublishDataPacket(
          this.roomHandle,
          TOPIC_CHAT,
          this.toArrayBuffer(this.encoder.encodeInto(wireJson)),
          true,
          isPriv && toId.length > 0 ? [toId] : []
        );
      }
    }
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

  public addWhiteboardStroke(stroke: WhiteboardStroke): void {
    if (this.whiteboardHandle <= 0) {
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

  public eraseWhiteboardObject(objectId: string): void {
    if (this.whiteboardHandle <= 0 || objectId.trim().length === 0) {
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
      this.syncMicSpeechPcmCallback();
      this.speechMode = MeetingSpeechMode.OFF;
      this.speechStatusText = '';
      this.notifyState();
      return;
    }

    this.speechMode = MeetingSpeechMode.STARTING;
    this.speechStatusText = AppStrings.get('speech_listening');
    this.notifyState();

    let started: boolean = false;
    if (this.settings.asrEngineMode === 'offline_auto') {
      started = await this.offlineSpeech.start(
        this.context,
        languageCode,
        (ev: OfflineAsrCaptionEvent) => {
          this.handleOfflineAsrCaption(ev);
        }
      );
      if (started) {
        await this.speechEngine.stop();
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
    let changed: boolean = false;
    for (const participant of this.state.participants) {
      if (!this.directoryNamedParticipants.has(participant.identity)) continue;
      const resolved: string = this.resolveEffectiveRemoteName(participant.identity, '');
      if (participant.displayName !== resolved) {
        participant.displayName = resolved;
        changed = true;
      }
    }
    if (changed) this.notifyState();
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
      this.recorder.stop();
      this.state.recordingStatus = this.recorder.getStatus();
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

  private buildRoomCallbacks(params: MeetingJoinParams, gen: number): NativeRoomCallbacks {
    return {
      onConnectionState: (connState: number, reason: number, message: string): void => {
        if (gen !== this.currentRoomGeneration) return;
        if (connState === KernelConnectionState.CONNECTED) {
          const recovered: boolean = this.state.reconnecting;
          this.retirePreviousRoomKeys();
          this.state.connected = true;
          this.state.reconnecting = false;
          this.state.reconnectAttempt = 0;
          this.state.errorBanner = '';
          if (this.meetingStartedAtMs <= 0) {
            this.meetingStartedAtMs = Date.now();
          }
          this.refreshHostAndSidFromNativeRoom();
          if (this.lifecycleDriver !== null) {
            this.nativeRoomConnectGen += 1;
            try {
              if (recovered) {
                this.lifecycleDriver.onReconnected(gen, this.nativeRoomConnectGen);
              } else {
                this.lifecycleDriver.onRoomConnected(gen, this.nativeRoomConnectGen);
              }
            } catch (_lcConnErr) {
              this.lifecycleDriver.dispatch(
                SessionLifecycleEventType.CONNECTED,
                0,
                '',
                this.networkMonitor.getCurrentPathKind()
              );
            }
          }
          if (recovered && this.mediaIntentDriver !== null) {
            try {
              const resIntent = this.mediaIntentDriver.onReconnectCompleted(gen);
              if (!resIntent.snapshot.micEffective && this.state.micEnabled) {
                this.state.micEnabled = false;
              }
            } catch (_miRecErr) {
            }
          }
          if (recovered && this.roomHandle > 0) {
            let localMediaReset: boolean = false;
            if (this.micTrackSid.length > 0 || this.audioSourceHandle > 0) {
              const resolvedMicSid: string = this.micTrackSid.length > 0
                ? KernelNativeBridge.roomResolveLocalTrackSid(this.roomHandle, this.micTrackSid)
                : '';
              if (resolvedMicSid.length > 0) {
                this.micTrackSid = resolvedMicSid;
              } else {
                this.micTrackSid = '';
                this.stopMicrophonePublish().catch((micStopErr: Object): void => {
                  CohavoraLogger.warn(LOG_TAG, 'reconnectedResetStaleMic', micStopErr);
                });
                if (this.state.micEnabled) {
                  this.state.micEnabled = false;
                  if (this.mediaIntentDriver !== null) {
                    try {
                      this.mediaIntentDriver.setUserMicDesired(gen, false);
                    } catch (_miResetMicErr) {
                    }
                  }
                }
                this.audioFocusController.notifyMuteHint(true);
                this.updateLocalAudioLevelFromNative();
                localMediaReset = true;
              }
            }
            const prevCamSid: string = this.cameraCapturer.getPublishedTrackSid();
            if (this.cameraCapturer.isActive() || prevCamSid.length > 0) {
              const resolvedCamSid: string = prevCamSid.length > 0
                ? KernelNativeBridge.roomResolveLocalTrackSid(this.roomHandle, prevCamSid)
                : '';
              if (resolvedCamSid.length > 0) {
                this.cameraCapturer.updatePublishedTrackSid(resolvedCamSid);
              } else {
                this.detachLocalCameraEffectsSource();
                this.cameraCapturer.clearPublishedTrackSid();
                this.camToggleChain = this.camToggleChain
                  .then(async (): Promise<void> => {
                    if (gen !== this.currentRoomGeneration) return;
                    if (!this.cameraCapturer.isActive() && this.cameraCapturer.getVideoSourceHandle() <= 0) {
                      await this.cameraCapturer.stopCapture(0);
                      return;
                    }
                    const liveCheckSid: string = this.cameraCapturer.getPublishedTrackSid();
                    if (
                      liveCheckSid.length === 0 ||
                      (this.roomHandle > 0 &&
                        !liveCheckSid.startsWith('pending_') &&
                        KernelNativeBridge.roomResolveLocalTrackSid(this.roomHandle, liveCheckSid).length === 0)
                    ) {
                      await this.cameraCapturer.stopCapture(0);
                    }
                  })
                  .catch((camStopErr: Object): void => {
                    CohavoraLogger.warn(LOG_TAG, 'reconnectedResetStaleCamera', camStopErr);
                  });
                if (this.state.cameraEnabled) {
                  this.state.cameraEnabled = false;
                  if (this.mediaIntentDriver !== null) {
                    try {
                      this.mediaIntentDriver.setUserCamDesired(
                        gen,
                        false,
                        this.state.frontCamera ? 'front' : 'back'
                      );
                    } catch (_miResetCamErr) {
                    }
                  }
                }
                this.state.frontCamera = this.cameraCapturer.isFrontCamera();
                localMediaReset = true;
              }
            }
            if (localMediaReset) {
              this.updateLocalParticipantFlags();
              this.notifyState();
            }
          }
          this.applyCurrentViewportMediaPlan(true);
          this.recorder.rebindRoom(this.roomHandle);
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
          if (this.state.micEnabled) {
            this.ensureMicPublished()
              .then((): void => {
                if (gen !== this.currentRoomGeneration) return;
                const shouldMute: boolean = !this.state.micEnabled;
                if (this.roomHandle > 0 && this.micTrackSid.length > 0) {
                  const syncedSid: string = this.micTrackSid;
                  try {
                    KernelNativeBridge.roomSetTrackMuted(
                      this.roomHandle,
                      syncedSid,
                      shouldMute,
                      (st: number, _detail: string): void => {
                        if (st === 15 && gen === this.currentRoomGeneration && this.micTrackSid === syncedSid) {
                          this.micTrackSid = '';
                          this.stopMicrophonePublish().finally((): void => {
                            if (gen !== this.currentRoomGeneration) return;
                            this.state.micEnabled = false;
                            this.audioFocusController.notifyMuteHint(true);
                            this.updateLocalAudioLevelFromNative();
                            this.updateLocalParticipantFlags();
                            this.notifyState();
                          });
                        }
                      }
                    );
                  } catch (err) {
                    CohavoraLogger.warn(LOG_TAG, 'connectedSyncMicTrackMuted', err as Object);
                  }
                }
                if (this.micCaptureHandle > 0) {
                  try {
                    KernelNativeBridge.micCaptureSetMuted(this.micCaptureHandle, shouldMute);
                  } catch (err) {
                    CohavoraLogger.warn(LOG_TAG, 'connectedSyncMicCaptureMuted', err as Object);
                  }
                }
                this.updateLocalParticipantFlags();
                if (this.lifecycleDriver !== null) {
                  try {
                    this.lifecycleDriver.onTrackStartupResult(gen, LIFECYCLE_TRACK_AUDIO, TRACK_STARTUP_READY, false);
                  } catch (_lcAudOkErr) {
                  }
                }
                this.notifyState();
              })
              .catch((err: Object): void => {
                CohavoraLogger.warn(LOG_TAG, 'connectedEnsureMicPublished', err);
                if (gen !== this.currentRoomGeneration) return;
                if (this.lifecycleDriver !== null) {
                  try {
                    this.lifecycleDriver.onTrackStartupResult(gen, LIFECYCLE_TRACK_AUDIO, TRACK_STARTUP_FAILED, false);
                  } catch (_lcAudFailErr) {
                  }
                }
                this.stopMicrophonePublish().finally((): void => {
                  if (gen !== this.currentRoomGeneration) return;
                  this.state.micEnabled = false;
                  this.audioFocusController.notifyMuteHint(true);
                  this.updateLocalAudioLevelFromNative();
                  this.updateLocalParticipantFlags();
                  this.state.errorBanner = AppStrings.get('media_mic_publish_failed');
                  this.notifyState();
                });
              });
          }
          if (this.state.cameraEnabled && this.roomHandle > 0 && !this.cameraCapturer.isActive()) {
            const connectRoom: number = this.roomHandle;
            const videoCodec: string = resolvePublishVideoCodec(
              this.settings.videoCodecPreference,
              this.settings.videoEncoderMode,
              this.state.e2eeEnabled
            );
            this.cameraCapturer
              .startCaptureAndPublish(
                connectRoom,
                this.state.frontCamera,
                this.settings.videoQuality,
                videoCodec
              )
              .then((): void => {
                if (gen !== this.currentRoomGeneration || !this.state.cameraEnabled) {
                  this.detachLocalCameraEffectsSource();
                  this.cameraCapturer.stopCapture(connectRoom).catch((stopErr: Object) => {
                    CohavoraLogger.warn(LOG_TAG, 'connectedStopStaleCamera', stopErr);
                  });
                  return;
                }
                this.attachLocalCameraEffectsSource();
                this.updateLocalParticipantFlags();
                if (this.lifecycleDriver !== null) {
                  try {
                    this.lifecycleDriver.onTrackStartupResult(gen, LIFECYCLE_TRACK_VIDEO, TRACK_STARTUP_READY, false);
                  } catch (_lcVidOkErr) {
                  }
                }
                this.notifyState();
              })
              .catch((err: Object): void => {
                CohavoraLogger.warn(LOG_TAG, 'connectedStartCameraCapture', err);
                if (gen !== this.currentRoomGeneration) return;
                if (this.lifecycleDriver !== null) {
                  try {
                    this.lifecycleDriver.onTrackStartupResult(gen, LIFECYCLE_TRACK_VIDEO, TRACK_STARTUP_FAILED, false);
                  } catch (_lcVidFailErr) {
                  }
                }
                this.detachLocalCameraEffectsSource();
                this.cameraCapturer.stopCapture(connectRoom).finally((): void => {
                  if (gen !== this.currentRoomGeneration) return;
                  this.state.cameraEnabled = false;
                  this.state.frontCamera = this.cameraCapturer.isFrontCamera();
                  this.updateLocalParticipantFlags();
                  this.state.errorBanner = AppStrings.get('media_camera_publish_failed');
                  this.notifyState();
                });
              });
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
          this.state.connected = false;
          this.state.reconnecting = true;
          this.invalidateQosSamples();
          if (this.lifecycleDriver !== null) {
            try {
              this.lifecycleDriver.onReconnecting(gen);
            } catch (_lcReconnErr) {
            }
            const snap: SessionLifecycleSnapshot = this.lifecycleDriver.dispatch(
              SessionLifecycleEventType.DISCONNECTED_RECOVERABLE,
              reason,
              message,
              this.networkMonitor.getCurrentPathKind()
            );
            this.state.reconnectAttempt = snap.attempt;
          }
          if (this.mediaIntentDriver !== null) {
            try {
              this.mediaIntentDriver.onReconnectStarted(gen);
            } catch (_miReconnErr) {
            }
          }
        } else if (connState === KernelConnectionState.FAILED || connState === KernelConnectionState.DISCONNECTED) {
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
          if (this.lifecycleDriver !== null) {
            try {
              this.lifecycleDriver.onDisconnected(gen);
            } catch (_lcDiscErr) {
              this.lifecycleDriver.dispatch(
                SessionLifecycleEventType.DISCONNECTED_FATAL,
                reason,
                message,
                this.networkMonitor.getCurrentPathKind()
              );
            }
          }
        }
        this.notifyState();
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
        if (gen !== this.currentRoomGeneration) return;
        if (eventType === 0) {
          const sid: string = participantSid ?? '';
          if ((this.participantSids.get(participantIdentity) ?? '') !== sid) {
            this.retireParticipantKey(participantIdentity);
            this.participantSids.set(participantIdentity, sid);
          }
          const resolvedSip: boolean =
            isSip === true || participantKind === KernelNativeBridge.PARTICIPANT_KIND_SIP;
          const activeHost: string =
            this.trustedHostIdentity.length > 0 ? this.trustedHostIdentity : params.hostIdentity;
          this.upsertRemoteParticipant(participantIdentity, participantName, activeHost, resolvedSip);
        } else if (eventType === 1) {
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
        muted: boolean
      ): void => {
        if (gen !== this.currentRoomGeneration) return;
        if (this.applyRemoteTrackEvent(eventType, participantIdentity, trackSid, source, kind, muted)) {
          this.scheduleBurstRoomSync(gen, false, true);
        }
      },

      onActiveSpeakers: (identities: Array<string>): void => {
        if (gen !== this.currentRoomGeneration) return;
        const speakerSet: Set<string> = new Set<string>(identities);
        let changed: boolean = false;
        for (let i: number = 0; i < this.state.participants.length; i++) {
          const p: ParticipantUiState = this.state.participants[i];
          const nextSpeaking: boolean = speakerSet.has(p.identity);
          if (p.isSpeaking !== nextSpeaking) {
            p.isSpeaking = nextSpeaking;
            changed = true;
          }
        }
        if (changed) {
          this.scheduleBurstRoomSync(gen, false, false);
        }
      },

      onDataPacket: (senderIdentity: string, topic: string, payload: ArrayBuffer,
        _reliable: boolean, origin: KernelSenderOrigin): void => {
        if (gen !== this.currentRoomGeneration) return;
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
          this.handleIncomingChatText(senderIdentity, text);
        } else if (
          topic === TOPIC_CHAT ||
          topic === 'lk.chat'
        ) {
          const text: string = this.decoder.decodeToString(new Uint8Array(payload));
          this.handleIncomingChatText(senderIdentity, text);
        }
      },

      onTextStream: (senderIdentity: string, topic: string, _streamId: string, text: string): void => {
        if (gen !== this.currentRoomGeneration) return;
        if (
          topic === TOPIC_CHAT ||
          topic === 'lk.chat' ||
          topic.length === 0
        ) {
          this.handleIncomingChatText(senderIdentity, text);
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
        channels: number
      ): void => {
        if (gen !== this.currentRoomGeneration) return;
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
        isTranslated: boolean
      ): void => {
        if (gen !== this.currentRoomGeneration) return;
        const cleanSpeaker: string = speakerIdentity.trim();
        const isLocal: boolean = cleanSpeaker.length > 0 && cleanSpeaker === this.state.localIdentity;
        const speakerName: string = this.resolveParticipantName(cleanSpeaker);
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
          isLocal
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
        this.notifyWhiteboard();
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
        } else if (this.chatTransferSession !== null) {
          this.chatTransferSession.onEncryptionChanged();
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
        KernelNativeBridge.micCaptureSetPcm16kCallback(this.micCaptureHandle, (pcm16kMono: ArrayBuffer): void => {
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

  private syncRemoteAudioPcmDemand(): void {
    if (this.roomHandle <= 0) {
      return;
    }
    try {
      KernelNativeBridge.roomSetRemoteAudioPcmEnabled(this.roomHandle, this.offlineSpeech.isRunning());
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'syncRemoteAudioPcmDemand', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  private async ensureMicPublished(): Promise<void> {
    if (this.micEnsurePromise !== null) {
      await this.micEnsurePromise;
      return;
    }
    const runPromise: Promise<void> = this.ensureMicPublishedInternal();
    this.micEnsurePromise = runPromise;
    try {
      await runPromise;
    } finally {
      if (this.micEnsurePromise === runPromise) {
        this.micEnsurePromise = null;
      }
    }
  }

  private async ensureMicPublishedInternal(): Promise<void> {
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
    this.audioSourceHandle = srcHandle;
    this.ensureMediaEffectsRuntimeBound();
    this.mediaEffectsController.bindAudioSource(srcHandle, true);

    let createdMicHandle: number = 0;
    try {
      const micCfg: NativeMicCaptureConfig = {
        sampleRate: 48000,
        channels: 1,
        initialMuted: false,
        enableHardware3A: this.resolveDesiredHardware3A()
      };
      const micHandle: number = KernelNativeBridge.micCaptureCreate(
        micCfg,
        srcHandle,
        (_stateCode: number, _detailCode: number): void => {
          // Capture state changes affect capture path only; never mute remote playout.
        }
      );
      if (micHandle > 0) {
        createdMicHandle = micHandle;
        this.micCaptureHandle = micHandle;
        KernelNativeBridge.micCaptureStart(micHandle);
      }
    } catch (err) {
      // Headless targets without audio capture hardware keep audio source handle for publish negotiation.
      CohavoraLogger.debug(LOG_TAG, 'micCaptureUnavailable', CohavoraLogger.formatSafeError(err as Object));
    }

    const pubOpts: NativePublishAudioOptions = {
      name: 'microphone',
      source: KernelTrackSource.MICROPHONE,
      dtx: true,
      red: true
    };

    let confirmedSid: string = '';
    try {
      confirmedSid = await KernelNativeBridge.roomPublishAudioTrackConfirmed(
        targetRoom,
        srcHandle,
        pubOpts
      );
    } catch (err) {
      this.cleanupFailedMicHandles(targetRoom, srcHandle, createdMicHandle);
      throw err as Error;
    }

    if (
      expectedGen !== this.currentRoomGeneration ||
      this.roomHandle !== targetRoom ||
      this.audioSourceHandle !== srcHandle ||
      confirmedSid.length === 0
    ) {
      if (confirmedSid.length > 0) {
        try {
          KernelNativeBridge.roomUnpublishTrack(targetRoom, confirmedSid);
        } catch (err) {
          CohavoraLogger.warn(LOG_TAG, 'unpublishStaleMicTrack', err as Object);
        }
      }
      this.cleanupFailedMicHandles(targetRoom, srcHandle, createdMicHandle);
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

  private cleanupFailedMicHandles(
    targetRoom: number,
    srcHandle: number,
    createdMicHandle: number
  ): void {
    this.stopMicLevelPolling();
    const micHandle: number = createdMicHandle > 0 ? createdMicHandle : this.micCaptureHandle;
    if (this.micCaptureHandle === micHandle) {
      this.micCaptureHandle = 0;
    }
    if (micHandle > 0) {
      try { KernelNativeBridge.micCaptureSetPcm16kCallback(micHandle, null); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'cleanupMicClearPcmCb', err as Object); }
      try { KernelNativeBridge.micCaptureAttachOfflineAsr(micHandle, 0, '', ''); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'cleanupMicDetachAsr', err as Object); }
      try { KernelNativeBridge.micCaptureAttachRecorder(micHandle, 0); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'cleanupMicDetachRec', err as Object); }
      try { KernelNativeBridge.micCaptureStop(micHandle); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'cleanupMicStop', err as Object); }
      try { KernelNativeBridge.micCaptureDestroy(micHandle); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'cleanupMicDestroy', err as Object); }
    }
    if (targetRoom > 0 && srcHandle > 0) {
      try {
        KernelNativeBridge.roomUnpublishTrack(targetRoom, `pending_audio:${srcHandle}`);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'cleanupMicUnpublishPending', err as Object);
      }
    }
    if (this.audioSourceHandle === srcHandle) {
      this.mediaEffectsController.unbindAudioSource();
      this.audioSourceHandle = 0;
    }
    if (srcHandle > 0) {
      try {
        KernelNativeBridge.audioSourceDestroy(srcHandle);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'cleanupAudioSourceDestroy', err as Object);
      }
    }
    this.micTrackSid = '';
  }

  private async stopMicrophonePublish(): Promise<void> {
    this.stopMicLevelPolling();
    const micHandle: number = this.micCaptureHandle;
    this.micCaptureHandle = 0;
    if (micHandle > 0) {
      try { KernelNativeBridge.micCaptureSetPcm16kCallback(micHandle, null); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'stopMicClearPcmCb', err as Object); }
      try { KernelNativeBridge.micCaptureAttachOfflineAsr(micHandle, 0, '', ''); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'stopMicDetachAsr', err as Object); }
      try { KernelNativeBridge.micCaptureAttachRecorder(micHandle, 0); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'stopMicDetachRec', err as Object); }
      try { KernelNativeBridge.micCaptureStop(micHandle); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'stopMicStop', err as Object); }
      try { KernelNativeBridge.micCaptureDestroy(micHandle); } catch (err) { CohavoraLogger.warn(LOG_TAG, 'stopMicDestroy', err as Object); }
    }

    if (this.roomHandle > 0) {
      if (this.micTrackSid.length > 0) {
        try {
          KernelNativeBridge.roomUnpublishTrack(this.roomHandle, this.micTrackSid);
        } catch (err) {
          CohavoraLogger.warn(LOG_TAG, 'stopMicUnpublishTrack', err as Object);
        }
      } else if (this.audioSourceHandle > 0) {
        try {
          KernelNativeBridge.roomUnpublishTrack(this.roomHandle, `pending_audio:${this.audioSourceHandle}`);
        } catch (err) {
          CohavoraLogger.warn(LOG_TAG, 'stopMicUnpublishPending', err as Object);
        }
      }
    }
    this.micTrackSid = '';

    if (this.audioSourceHandle > 0) {
      const h: number = this.audioSourceHandle;
      this.mediaEffectsController.unbindAudioSource();
      this.audioSourceHandle = 0;
      try {
        KernelNativeBridge.audioSourceDestroy(h);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'stopMicDestroyAudioSource', err as Object);
      }
    }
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
    this.state.chatMessages.push(msg);
    this.state.chatMessages.sort((a: ChatMessage, b: ChatMessage): number => a.displayOrder - b.displayOrder);
    if (this.state.chatMessages.length > 500) {
      this.state.chatMessages.splice(0, this.state.chatMessages.length - 500);
    }
    this.markChatMutated();
  }

  private handleIncomingChatText(senderIdentity: string, text: string): void {
    const parsed: NativeChatParsedPacket | null = BusinessNativeBridge.chatParsePacket(
      text,
      this.state.localIdentity
    );
    const senderName: string = this.resolveParticipantName(senderIdentity);
    if (parsed !== null) {
      if (parsed.kind === 7) {
        return;
      }
      if (parsed.kind === 2) {
        const recallKey: string = parsed.messageId.trim();
        const attSeqPrefix: string = 'attachment-seq/';
        const isAttSeq: boolean = recallKey.startsWith(attSeqPrefix);
        let parsedAttSeq: number = -1;
        if (isAttSeq) {
          const seqNum: number = Number(recallKey.substring(attSeqPrefix.length));
          if (Number.isFinite(seqNum) && seqNum > 0) {
            parsedAttSeq = Math.floor(seqNum);
          }
        }
        const scopedCandidateId: string = (!isAttSeq && recallKey.length > 0 && senderIdentity.length > 0)
          ? BusinessNativeBridge.chatFormatRemoteUiId(senderIdentity, recallKey, 0, 0)
          : '';
        let recalledAny: boolean = false;
        for (let i: number = 0; i < this.state.chatMessages.length; i++) {
          const entry: ChatMessage = this.state.chatMessages[i];
          let matches: boolean = false;
          if (isAttSeq) {
            matches = parsedAttSeq > 0 && entry.attachment !== null && entry.wireSeq === parsedAttSeq;
          } else if (recallKey.length > 0) {
            matches =
              entry.messageId === recallKey ||
              (scopedCandidateId.length > 0 && entry.messageId === scopedCandidateId) ||
              (entry.wireMessageId !== undefined && entry.wireMessageId === recallKey);
          }
          if (!matches || entry.recalled === true) {
            continue;
          }
          if (!BusinessNativeBridge.chatCanRemoteRecall(senderIdentity, entry.isLocal, entry.senderIdentity)) {
            continue;
          }
          entry.recalled = true;
          entry.text = '';
          entry.attachment = null;
          recalledAny = true;
        }
        if (recalledAny) {
          this.markChatMutated();
          this.notifyState();
        }
        return;
      }
      if (parsed.kind === 3 || parsed.kind === 4) {
        if (this.chatTransferSession !== null) {
          const res: NativeAttachmentStepListResult | null = this.chatTransferSession.onMediaPacketRaw(
            this.makeParticipantKey(senderIdentity),
            senderName,
            this.state.localIdentity,
            text,
            Date.now()
          );
          if (res !== null) {
            this.applyAttachmentSteps(res.steps);
          }
        }
        return;
      }
      if (parsed.kind === 5) {
        if (this.chatTransferSession !== null && this.roomHandle > 0) {
          const resReq: NativeOutboundResumeResult | null = this.chatTransferSession.handleResumeRequest(
            senderIdentity,
            this.state.localIdentity,
            text,
            Date.now()
          );
          if (resReq !== null) {
            if (resReq.emitUnavailable && resReq.unavailablePacketJson.length > 0) {
              const dst: Array<string> = resReq.destinationIdentity.length > 0 ? [resReq.destinationIdentity] : [];
              KernelNativeBridge.roomPublishDataPacket(
                this.roomHandle,
                TOPIC_CHAT,
                this.toArrayBuffer(this.encoder.encodeInto(resReq.unavailablePacketJson)),
                true,
                dst
              );
            }
            if (resReq.queuedReplay) {
              this.ensureOutboundPumpStarted();
            }
          }
        }
        return;
      }
      if (parsed.kind === 6) {
        if (this.chatTransferSession !== null) {
          const resUnavail: NativeAttachmentStepListResult | null = this.chatTransferSession.onMediaUnavailable(
            this.makeParticipantKey(senderIdentity),
            parsed.transferId,
            Date.now()
          );
          if (resUnavail !== null) {
            this.applyAttachmentSteps(resUnavail.steps);
          }
        }
        return;
      }
      const wireMsgId: string = parsed.messageId.trim();
      const nowMs: number = Date.now();
      if (wireMsgId.length > 0 && this.chatTextDedupHandle > 0) {
        const pKey: NativeParticipantIdentityKey = this.makeParticipantKey(senderIdentity);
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
    if (rawWireId.length > 0 && this.chatTextDedupHandle > 0) {
      const pKey: NativeParticipantIdentityKey = this.makeParticipantKey(senderIdentity);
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

  private applyAttachmentSteps(steps: Array<NativeAttachmentStep>): void {
    if (steps.length === 0) {
      return;
    }
    let changed: boolean = false;
    for (let i: number = 0; i < steps.length; i++) {
      const s: NativeAttachmentStep = steps[i];
      if (s.status === 0) {
        continue;
      }
      changed = true;
      let existing: ChatMessage | null = null;
      for (let j: number = 0; j < this.state.chatMessages.length; j++) {
        const cm: ChatMessage = this.state.chatMessages[j];
        if (cm.messageId === s.uiTransferId || (cm.attachment !== null && cm.attachment.attachmentId === s.uiTransferId)) {
          existing = cm;
          break;
        }
      }
      const pendingAsyncPersist: boolean = s.status === 3 && s.completedBytes !== null && this.chatTransferSession !== null;
      const meta: ChatAttachmentMetadata = {
        attachmentId: s.uiTransferId,
        fileName: s.fileName,
        mimeType: s.mediaType.length > 0 ? s.mediaType : 'application/octet-stream',
        sizeBytes: s.totalSize,
        sha256Hex: s.fileHashHex,
        localUri: '',
        thumbnailBase64: ''
      };
      if (existing !== null) {
        existing.transferProgress = s.status === 3 ? (pendingAsyncPersist ? 99 : 100) : s.progress;
        existing.transferFailed = s.status === 4;
      } else {
        this.pushChatMessage({
          messageId: s.uiTransferId,
          senderIdentity: s.senderIdentity,
          senderName: s.senderName.length > 0 ? s.senderName : this.resolveParticipantName(s.senderIdentity),
          text: '',
          timestampMs: Date.now(),
          isLocal: s.senderIdentity === this.state.localIdentity,
          attachment: meta,
          displayOrder: ++this.chatDisplayOrderCounter,
          wireSeq: s.seq,
          isPrivate: s.isPrivate,
          recipientIdentity: s.recipientIdentity,
          recalled: false,
          transferProgress: s.status === 3 ? (pendingAsyncPersist ? 99 : 100) : s.progress,
          transferFailed: s.status === 4
        });
      }
      if (pendingAsyncPersist && s.completedBytes !== null) {
        this.finalizeInboundAttachmentAsync(s, this.currentRoomGeneration).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'finalizeInboundAttachmentAsync', err);
        });
      }
    }
    if (changed) {
      this.markChatMutated();
      this.notifyState();
    }
  }

  private async finalizeInboundAttachmentAsync(s: NativeAttachmentStep, gen: number): Promise<void> {
    const session: ChatTransferSession | null = this.chatTransferSession;
    if (session === null || s.completedBytes === null) {
      return;
    }
    const localUri: string = await session.persistCompletedBytesAsync(
      this.context.cacheDir,
      s.fileName,
      s.completedBytes
    );
    if (gen !== this.currentRoomGeneration || this.chatTransferSession !== session) {
      return;
    }
    session.commitCompletedTransfer(s.key, Date.now());
    for (let j: number = 0; j < this.state.chatMessages.length; j++) {
      const cm: ChatMessage = this.state.chatMessages[j];
      if (cm.messageId === s.uiTransferId || (cm.attachment !== null && cm.attachment.attachmentId === s.uiTransferId)) {
        if (localUri.length > 0 && cm.attachment !== null) {
          cm.attachment.localUri = localUri;
        }
        cm.transferProgress = 100;
        cm.transferFailed = false;
        this.markChatMutated();
        this.notifyState();
        break;
      }
    }
  }

  private ensureOutboundPumpStarted(): void {
    if (this.outboundPumpTimerId >= 0) {
      return;
    }
    this.outboundPumpTimerId = setInterval(() => {
      this.pumpOutboundTransfers();
    }, 30);
  }

  private stopOutboundPump(): void {
    if (this.outboundPumpTimerId >= 0) {
      clearInterval(this.outboundPumpTimerId);
      this.outboundPumpTimerId = -1;
    }
    this.outboundPumping = false;
  }

  private pumpOutboundTransfers(): void {
    if (this.outboundPumping || this.roomHandle <= 0 || this.chatTransferSession === null) {
      return;
    }
    this.outboundPumping = true;
    try {
      const buffered: number = KernelNativeBridge.roomGetReliableBufferedAmount(this.roomHandle);
      const peers: Array<string> = this.collectRemoteIdentities();
      const poll: NativeOutboundPollResult | null = this.chatTransferSession.pollNextPacket(
        Date.now(),
        buffered,
        peers
      );
      if (poll === null || poll.action === 0) {
        this.stopOutboundPump();
        return;
      }
      if (poll.action === 1) {
        return;
      }
      if ((poll.action === 2 || poll.action === 3) && poll.packetJson.length > 0) {
        KernelNativeBridge.roomPublishDataPacket(
          this.roomHandle,
          TOPIC_CHAT,
          this.toArrayBuffer(this.encoder.encodeInto(poll.packetJson)),
          true,
          poll.destinations
        );
        this.chatTransferSession.markPacketSent(Date.now());
        const pendingPrimary: boolean = this.chatTransferSession.hasPendingPrimaryCommit(poll.messageId);
        for (let i: number = 0; i < this.state.chatMessages.length; i++) {
          const m: ChatMessage = this.state.chatMessages[i];
          if (m.messageId === poll.messageId) {
            m.transferProgress = (poll.completed && !pendingPrimary) ? 100 : poll.progress;
            this.markChatMutated();
            this.notifyState();
            break;
          }
        }
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'pumpOutboundTransfers', err as Object);
    } finally {
      this.outboundPumping = false;
    }
  }

  private retirePreviousRoomKeys(): void {
    if (this.roomHandle <= 0 || this.participantIncarnations.size === 0) return;
    let generation: number;
    try {
      generation = KernelNativeBridge.roomGetSessionGeneration(this.roomHandle);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'connectedParticipantGeneration', err as Object);
      return;
    }
    if (generation <= 0) return;
    // A full restart can leave the roster unchanged. A soft resume keeps its generation.
    this.participantIncarnations.forEach((key: NativeParticipantIdentityKey, identity: string): void => {
      if (key.nativeRoomGeneration !== generation) this.retireParticipantKey(identity, true);
    });
  }

  private makeParticipantKey(identity: string): NativeParticipantIdentityKey {
    const generation: number = this.roomHandle > 0 ? KernelNativeBridge.roomGetSessionGeneration(this.roomHandle) : 0;
    const old: NativeParticipantIdentityKey | undefined = this.participantIncarnations.get(identity);
    if (old !== undefined) {
      if (old.nativeRoomGeneration === generation) return old;
      if (generation > 0) this.retireParticipantKey(identity, true);
    }
    const key: NativeParticipantIdentityKey = {
      nativeRoomGeneration: generation,
      incarnation: ++this.participantIncarnationCounter,
      sid: this.participantSids.get(identity) ?? '',
      identity: identity
    };
    if (generation > 0 || old === undefined) this.participantIncarnations.set(identity, key);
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
      if (localAffected && this.state.micEnabled) {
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
      if (this.state.micEnabled) {
        this.toggleMicrophone(true, true).catch((err: Object) => {
          CohavoraLogger.warn(LOG_TAG, 'moderationMuteSelf', err);
        });
      }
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
    const resolvedName: string = this.resolveEffectiveRemoteName(identity, displayName);
    for (const participant of this.state.participants) {
      if (participant.identity !== identity) continue;
      if (nativeName) {
        this.directoryNamedParticipants.delete(identity);
        participant.displayName = resolvedName;
      } else if (this.directoryNamedParticipants.has(identity) ||
        participant.displayName === identity || this.isPlaceholderParticipantName(participant.displayName)) {
        this.directoryNamedParticipants.add(identity);
        participant.displayName = resolvedName;
      }
      participant.isSip = isSip;
      return;
    }
    if (!nativeName) this.directoryNamedParticipants.add(identity);
    this.state.participants.push({
      identity: identity,
      displayName: resolvedName,
      faceUrl: '',
      role: identity === hostIdentity
        ? ParticipantRole.HOST
        : this.resolveParticipantRoleForIdentity(identity),
      isLocal: identity === this.state.localIdentity,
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
      isSip: isSip
    });
  }

  private retireParticipantKey(identity: string, keepSid: boolean = false): void {
    const key: NativeParticipantIdentityKey | undefined = this.participantIncarnations.get(identity);
    this.participantIncarnations.delete(identity);
    if (!keepSid) this.participantSids.delete(identity);
    if (key !== undefined && this.chatTransferSession !== null) {
      const result = this.chatTransferSession.cancelParticipantTransfers(key, Date.now());
      if (result !== null) this.applyAttachmentSteps(result.steps);
    }
  }

  private removeRemoteParticipant(identity: string): void {
    this.state.participants = this.state.participants.filter(
      (p: ParticipantUiState) => p.identity !== identity
    );
    this.retireParticipantKey(identity);
    this.directoryNamedParticipants.delete(identity);
    if (this.state.activeShareParticipantId === identity) {
      this.state.activeShareParticipantId = '';
      this.state.activeShareTrackSid = '';
      this.annotationBus.setActiveShareScope('', '');
      this.syncRemoteControlShareTarget();
    }
  }

  private applyRemoteTrackEvent(
    eventType: number,
    identity: string,
    trackSid: string,
    source: number,
    kind: number,
    muted: boolean
  ): boolean {
    const active: boolean = eventType === 0 && !muted;
    let changed: boolean = false;
    for (let i: number = 0; i < this.state.participants.length; i++) {
      const p: ParticipantUiState = this.state.participants[i];
      if (p.identity !== identity) {
        continue;
      }
      if (kind === KernelTrackKind.AUDIO && source !== KernelTrackSource.SCREEN_SHARE_AUDIO) {
        const nextMuted: boolean = !active;
        if (p.micMuted !== nextMuted) {
          p.micMuted = nextMuted;
          changed = true;
        }
      } else if (kind === KernelTrackKind.VIDEO && source === KernelTrackSource.SCREEN_SHARE) {
        if (eventType !== 0 && p.screenShareTrackSid !== trackSid) return false;
        const nextShareEnabled: boolean = eventType === 0;
        const nextShareSid: string = eventType === 0 ? trackSid : '';
        if (p.screenShareEnabled !== nextShareEnabled) {
          p.screenShareEnabled = nextShareEnabled;
          changed = true;
        }
        if (p.screenShareTrackSid !== nextShareSid) {
          p.screenShareTrackSid = nextShareSid;
          changed = true;
        }
        if (eventType === 0) {
          if (this.state.activeShareParticipantId !== identity || this.state.activeShareTrackSid !== trackSid) {
            this.state.activeShareParticipantId = identity;
            this.state.activeShareTrackSid = trackSid;
            this.annotationBus.setActiveShareScope(identity, trackSid);
            this.syncRemoteControlShareTarget();
            changed = true;
          }
        } else if (this.state.activeShareParticipantId === identity && this.state.activeShareTrackSid === trackSid) {
          this.state.activeShareParticipantId = '';
          this.state.activeShareTrackSid = '';
          this.annotationBus.setActiveShareScope('', '');
          this.syncRemoteControlShareTarget();
          changed = true;
        }
      } else if (kind === KernelTrackKind.VIDEO) {
        if (eventType !== 0 && p.cameraTrackSid !== trackSid) return false;
        const nextCamSid: string = eventType === 0 ? trackSid : '';
        if (p.cameraEnabled !== active) {
          p.cameraEnabled = active;
          changed = true;
        }
        if (p.cameraTrackSid !== nextCamSid) {
          p.cameraTrackSid = nextCamSid;
          changed = true;
        }
      }
      break;
    }
    return changed;
  }

  private updateLocalParticipantFlags(): void {
    for (let i: number = 0; i < this.state.participants.length; i++) {
      const p: ParticipantUiState = this.state.participants[i];
      if (p.isLocal) {
        p.micMuted = !this.state.micEnabled;
        p.cameraEnabled = this.state.cameraEnabled;
        p.cameraTrackSid = this.cameraCapturer.getPublishedTrackSid();
        p.screenShareEnabled = this.state.screenShareEnabled;
        p.screenShareTrackSid = this.screenShareManager.getPublishedTrackSid();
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
    this.stopMicLevelPolling();
    this.micLevelTimerId = setInterval(() => {
      this.updateLocalAudioLevelFromNative();
    }, 150);
  }

  private stopMicLevelPolling(): void {
    if (this.micLevelTimerId >= 0) {
      clearInterval(this.micLevelTimerId);
      this.micLevelTimerId = -1;
    }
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
    this.stopQosPolling();
    this.qosPollTimerId = setInterval(async () => {
      const room: number = this.roomHandle;
      if (room <= 0 || !this.state.connected || this.state.reconnecting) {
        return;
      }
      const expired: QosMetricsSnapshot | null = this.qosTracker.expireLatest();
      if (expired !== null) {
        this.publishQosSample(expired);
      }
      if (this.qosRoomsInFlight.has(room)) {
        return;
      }
      this.qosRoomsInFlight.add(room);
      const epoch: number = this.qosSampleEpoch;
      try {
        const snap: QosMetricsSnapshot | null = await this.qosTracker.sampleRoom(room,
          (): boolean => this.roomHandle === room && this.qosSampleEpoch === epoch &&
            this.qosPollTimerId >= 0 && this.state.connected && !this.state.reconnecting);
        if (snap === null || this.qosSampleEpoch !== epoch) return;
        if (this.state.connected && (this.whiteboardHandle <= 0 || this.trustedHostIdentity.length === 0)) {
          this.refreshHostAndSidFromNativeRoom();
        }
        this.publishQosSample(snap);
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
      } finally {
        this.qosRoomsInFlight.delete(room);
      }
    }, 2000);
  }

  private stopQosPolling(): void {
    this.qosSampleEpoch++;
    if (this.qosPollTimerId >= 0) {
      clearInterval(this.qosPollTimerId);
      this.qosPollTimerId = -1;
    }
  }

  private invalidateQosSamples(): void {
    this.qosSampleEpoch++;
    this.qosTracker.reset();
    this.publishQosSample(this.qosTracker.getLatest());
  }

  private publishQosSample(sample: QosMetricsSnapshot): void {
    for (let i: number = 0; i < this.qosListeners.length; i++) {
      this.qosListeners[i](sample);
    }
  }

  private clearBurstRoomSync(): void {
    if (this.burstSyncTimerId >= 0) {
      clearTimeout(this.burstSyncTimerId);
      this.burstSyncTimerId = -1;
    }
    this.burstSyncNeedsHostRefresh = false;
    this.burstSyncNeedsPlan = false;
  }

  private scheduleBurstRoomSync(gen: number, refreshHost: boolean, applyPlan: boolean): void {
    if (refreshHost) {
      this.burstSyncNeedsHostRefresh = true;
    }
    if (applyPlan) {
      this.burstSyncNeedsPlan = true;
    }
    if (this.burstSyncTimerId >= 0) {
      return;
    }
    this.burstSyncTimerId = setTimeout(() => {
      this.burstSyncTimerId = -1;
      const doHost: boolean = this.burstSyncNeedsHostRefresh;
      const doPlan: boolean = this.burstSyncNeedsPlan;
      this.burstSyncNeedsHostRefresh = false;
      this.burstSyncNeedsPlan = false;
      if (gen !== this.currentRoomGeneration || this.roomHandle <= 0) {
        return;
      }
      if (doHost) {
        this.refreshHostAndSidFromNativeRoom();
      }
      if (doPlan) {
        this.applyCurrentViewportMediaPlan();
      }
      this.notifyState();
    }, 100);
  }

  private notifyState(notice: string = ''): void {
    const snapshot: MeetingUiState = cloneMeetingUiState(this.state, this.getSharedChatSnapshot());
    for (let i: number = 0; i < this.stateListeners.length; i++) {
      this.stateListeners[i](snapshot, notice);
    }
  }

  private notifyWhiteboard(): void {
    for (let i: number = 0; i < this.whiteboardListeners.length; i++) {
      this.whiteboardListeners[i](this.whiteboardScene);
    }
  }
}
