// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { JSON, util } from '@kit.ArkTS';
import {
  BusinessNativeBridge,
  KernelConnectionState,
  KernelNativeBridge,
  KernelTrackKind,
  KernelTrackSource,
  NativeAttachmentStep,
  NativeAttachmentStepListResult,
  NativeAudioSourceConfig,
  NativeChatParsedPacket,
  NativeConnectOptions,
  NativeE2eeRatchetResult,
  NativeE2eeStatus,
  NativeMicCaptureConfig,
  NativeOutboundEnqueueResult,
  NativeOutboundPollResult,
  NativeOutboundResumeResult,
  NativeParticipantIdentityKey,
  NativePublishAudioOptions,
  NativeRoomCallbacks,
  NativeViewportMediaPlan,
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
  WhiteboardScene,
  WhiteboardStroke,
  cloneMeetingUiState,
  createDefaultAiAgentProfile,
  createDefaultAiSpeechProfile,
  createDefaultUserSettings,
  createEmptyQosSnapshot,
  createEmptyWhiteboardScene,
  createIdleRemoteControlState,
  createInitialMeetingUiState,
  resolvePublishVideoCodec
} from 'core_model';
import { JsonFieldReader } from 'core_network';
import { AiSecretStore } from 'core_storage';
import { AiModelCapabilitiesResolver } from './AiModelCapabilities';
import {
  AnnotationSyncBus,
  TOPIC_ANNOTATION,
  TOPIC_ANNOTATION_V1,
  TOPIC_ANNOTATION_V2
} from './AnnotationSyncBus';
import {
  ChatTransferSession,
  TOPIC_CHAT_DATA
} from './ChatAttachmentCoordinatorBridge';
import { CrashEvidenceRecord, CrashEvidenceStore } from './CrashEvidenceStore';
import { DiagnosticsSupport } from './DiagnosticsSupport';
import { LiveTranscriptAggregator } from './LiveTranscriptAggregator';
import { LocalMeetingRecorder } from './LocalMeetingRecorder';
import {
  MeetingModerationCodec,
  ModerationCommandType,
  ModerationPacket,
  StreamOperateEvent,
  TOPIC_CONTROL,
  TOPIC_MODERATION
} from './MeetingModerationCodec';
import { NativeMediaIntentDriver } from './NativeMediaIntentDriver';
import { NativeRemoteControlSession } from './NativeRemoteControlSession';
import { NativeSessionLifecycleDriver } from './NativeSessionLifecycleDriver';
import { OhosAudioFocusController } from './OhosAudioFocusController';
import { OhosAudioRouteController } from './OhosAudioRouteController';
import { OhosCameraCapturer } from './OhosCameraCapturer';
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
const TOPIC_WHITEBOARD: string = 'cohavora.whiteboard';
const TOPIC_WHITEBOARD_V1: string = 'cohavora.whiteboard.v1';

export type MeetingStateListener = (state: MeetingUiState) => void;
export type WhiteboardSceneListener = (scene: WhiteboardScene) => void;
export type QosUpdateListener = (qos: QosMetricsSnapshot) => void;
export type MeetingDisconnectNoticeListener = (reasonCode: string, message: string) => void;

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
  private remoteControlSession: NativeRemoteControlSession | null = null;
  private chatTransferSession: ChatTransferSession | null = null;

  private roomHandle: number = 0;
  private whiteboardHandle: number = 0;
  private audioSourceHandle: number = 0;
  private micTrackSid: string = '';
  private micCaptureHandle: number = 0;
  private micEnsurePromise: Promise<void> | null = null;
  private micLevelTimerId: number = -1;
  private samplingRoom: number = 0;
  private qosPollTimerId: number = -1;
  private outboundPumpTimerId: number = -1;
  private outboundPumping: boolean = false;
  private chatSeq: number = 0;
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
  private participantNameResolver: ((identity: string) => string) | null = null;
  private preLeaveTranscriptHook: ((snapshot: MeetingUiState) => void) | null = null;
  private disconnectNoticeListener: MeetingDisconnectNoticeListener | null = null;
  private viewportLayoutMode: number = 0;
  private viewportPage: number = 0;
  private viewportMaxTiles: number = 9;
  private viewportWidth: number = 1280;
  private viewportHeight: number = 720;
  private viewportVisibleIdentities: Array<string> = [];
  private participantIncarnationCounter: number = 1;
  private participantIncarnations: Map<string, number> = new Map<string, number>();
  private participantSids: Map<string, string> = new Map<string, string>();

  private settings: UserSettings = createDefaultUserSettings();
  private resolvedChatApiKey: string = '';
  private resolvedSpeechApiKey: string = '';
  private resolvedTranslationApiKey: string = '';
  private state: MeetingUiState = createInitialMeetingUiState();
  private whiteboardScene: WhiteboardScene = createEmptyWhiteboardScene();

  private stateListeners: Array<MeetingStateListener> = [];
  private whiteboardListeners: Array<WhiteboardSceneListener> = [];
  private qosListeners: Array<QosUpdateListener> = [];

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
      this.notifyState();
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
      this.notifyState();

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
          } catch (_) {}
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
    return this.settings.echoCancellation || this.settings.noiseSuppression || this.settings.autoGainControl;
  }

  private readCachedProfileSecret(storageKey: string): string {
    try {
      return AiSecretStore.getShared(this.context).getCachedSecret(storageKey).trim();
    } catch (_) {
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
      } catch (_) {}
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

  public getState(): MeetingUiState {
    return cloneMeetingUiState(this.state);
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
    const crashes: Array<CrashEvidenceRecord> = this.crashEvidenceStore.loadRecent();
    const snap: QosMetricsSnapshot = this.qosTracker.getLatest();
    const out: Record<string, Object> = {};
    out['exportedAtMs'] = Date.now();
    out['meetingId'] = this.state.meetingId;
    out['meetingNumber'] = this.state.meetingNumber;
    out['redactedSummary'] = DiagnosticsSupport.buildRedactedReport(
      serverUrl,
      this.state.meetingId,
      snap,
      crashes
    );
    out['latestQos'] = snap;
    out['qosHistoryCount'] = this.qosTracker.getHistory().length;
    out['mediaPlanSummary'] = this.getMediaPlanSummaryJson();
    out['recentCrashCount'] = crashes.length;
    out['recentCrashes'] = crashes;
    return JSON.stringify(out);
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

  public getRemoteControlState(): RemoteControlSessionState {
    if (this.remoteControlSession !== null) {
      return this.remoteControlSession.currentState();
    }
    return createIdleRemoteControlState();
  }

  public requestRemoteControl(): void {
    const sharerId: string = this.state.activeShareParticipantId;
    if (this.roomHandle <= 0 || sharerId.length === 0 || sharerId === this.state.localIdentity) {
      return;
    }
    const reqObj: Record<string, Object> = {};
    reqObj['action'] = 'request';
    reqObj['controllerIdentity'] = this.state.localIdentity;
    reqObj['targetIdentity'] = sharerId;
    reqObj['timestampMs'] = Date.now();
    KernelNativeBridge.roomPublishDataPacket(
      this.roomHandle,
      'cohavora.remote_control',
      this.toArrayBuffer(this.encoder.encodeInto(JSON.stringify(reqObj))),
      true,
      [sharerId]
    );
  }

  public releaseRemoteControl(): void {
    if (this.roomHandle <= 0) {
      return;
    }
    const targetId: string = this.state.activeShareParticipantId;
    if (this.remoteControlSession !== null) {
      this.remoteControlSession.applyGrant(
        false,
        this.state.localIdentity,
        this.findLocalDisplayName(),
        targetId,
        this.state.localIdentity,
        0,
        true
      );
    }
    const relObj: Record<string, Object> = {};
    relObj['action'] = 'release';
    relObj['controllerIdentity'] = this.state.localIdentity;
    relObj['targetIdentity'] = targetId;
    relObj['timestampMs'] = Date.now();
    KernelNativeBridge.roomPublishDataPacket(
      this.roomHandle,
      'cohavora.remote_control',
      this.toArrayBuffer(this.encoder.encodeInto(JSON.stringify(relObj))),
      true,
      targetId.length > 0 ? [targetId] : []
    );
  }

  public sendRemoteControlPayload(payload: ArrayBuffer): void {
    if (this.roomHandle <= 0 || payload.byteLength === 0) {
      return;
    }
    const targetId: string = this.state.activeShareParticipantId;
    KernelNativeBridge.roomPublishDataPacket(
      this.roomHandle,
      'cohavora.remote_control',
      payload,
      false,
      targetId.length > 0 ? [targetId] : []
    );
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

  public async joinMeeting(params: MeetingJoinParams): Promise<void> {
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
        if (this.micCaptureHandle > 0) {
          try {
            KernelNativeBridge.micCaptureSetMuted(this.micCaptureHandle, interrupted || !this.state.micEnabled);
          } catch (_) {}
        }
      },
      onDuckChanged: (_ducked: boolean) => {}
    });
    if (gen !== this.currentRoomGeneration) {
      return;
    }
    await this.audioRouteController.start(this.settings.speakerDefaultOn);
    if (gen !== this.currentRoomGeneration) {
      return;
    }

    const driver: NativeSessionLifecycleDriver = new NativeSessionLifecycleDriver();
    this.lifecycleDriver = driver;
    driver.dispatch(
      SessionLifecycleEventType.START_CONNECT,
      0,
      '',
      this.networkMonitor.getCurrentPathKind()
    );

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
          joinedAtMs: Date.now()
        }
      ],
      chatMessages: [],
      transcripts: [],
      captionSettings: this.state.captionSettings,
      recordingStatus: this.recorder.getStatus(),
      errorBanner: ''
    };
    this.notifyState();

    try {
      const callbacks: NativeRoomCallbacks = this.buildRoomCallbacks(params, gen);
      const room: number = KernelNativeBridge.roomCreate(callbacks);
      this.roomHandle = room;
      this.remoteControlSession = new NativeRemoteControlSession(room);
      this.chatTransferSession = new ChatTransferSession();
      this.chatSeq = 0;
      this.participantIncarnations.clear();
      this.participantSids.clear();

      if (params.e2eeEnabled) {
        const keyBytes: Uint8Array = this.encoder.encodeInto(params.e2eePassphrase);
        KernelNativeBridge.roomE2eeSetSharedKey(room, this.toArrayBuffer(keyBytes), 0);
        KernelNativeBridge.roomE2eeSetEnabled(room, true);
        this.state.e2eeEnabled = KernelNativeBridge.roomE2eeGetStatus(room).enabled;
        if (!this.state.e2eeEnabled) throw new Error(AppStrings.get('error_encrypted_join'));
      }

      const connectOpts: NativeConnectOptions = {
        url: params.livekitUrl,
        token: params.livekitToken,
        autoSubscribe: false,
        adaptiveStream: true,
        dynacast: true,
        connectTimeoutMs: 12000
      };
      KernelNativeBridge.roomConnectAsync(room, connectOpts);
      this.startQosPolling();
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
      } catch (_) {}
    }
    this.autoCaptionTriggeredForJoin = false;
    this.currentRoomGeneration += 1;
    this.meetingStartedAtMs = 0;
    const preStopPath: string = this.recorder.getStatus().outputPath;
    if (preStopPath.length > 0) {
      this.lastRecordingPath = preStopPath;
    }
    this.viewportVisibleIdentities = [];
    this.stopQosPolling();
    this.stopOutboundPump();
    this.stopMicLevelPolling();
    if (this.micCaptureHandle > 0) {
      try { KernelNativeBridge.micCaptureSetPcm16kCallback(this.micCaptureHandle, null); } catch (_) {}
      try { KernelNativeBridge.micCaptureAttachOfflineAsr(this.micCaptureHandle, 0, '', ''); } catch (_) {}
      try { KernelNativeBridge.micCaptureAttachRecorder(this.micCaptureHandle, 0); } catch (_) {}
    }
    this.offlineSpeech.stop();
    this.captionAgentController.stop();
    this.standaloneTranslationQueue.stop();
    this.speechMode = MeetingSpeechMode.OFF;
    this.speechStatusText = '';
    await this.speechEngine.stop();
    this.state.connected = false;
    this.recorder.stop();
    await this.screenShareManager.stopScreenShare(this.roomHandle);
    await this.cameraCapturer.stopCapture(this.roomHandle);
    await this.stopMicrophonePublish();

    if (this.chatTransferSession !== null) {
      this.chatTransferSession.destroy();
      this.chatTransferSession = null;
    }

    if (this.whiteboardHandle > 0) {
      const wb: number = this.whiteboardHandle;
      this.whiteboardHandle = 0;
      try {
        KernelNativeBridge.whiteboardDestroy(wb);
      } catch (_) {}
    }

    if (this.remoteControlSession !== null) {
      this.remoteControlSession.close();
      this.remoteControlSession = null;
    }

    if (this.roomHandle > 0) {
      const r: number = this.roomHandle;
      this.roomHandle = 0;
      try {
        KernelNativeBridge.roomE2eeZeroSharedKey(r);
      } catch (_zErr) {}
      try {
        KernelNativeBridge.roomDisconnect(r);
      } catch (_) {}
      try {
        KernelNativeBridge.roomDestroy(r);
      } catch (_) {}
    }
    this.state.e2eeStatusText = '';
    this.state.e2eeRecoveryNeeded = false;

    if (this.lifecycleDriver !== null) {
      this.lifecycleDriver.dispatch(SessionLifecycleEventType.LEAVE, 0, reason);
      this.lifecycleDriver.close();
      this.lifecycleDriver = null;
    }

    this.audioFocusController.stop();
    this.audioRouteController.stop();
    this.networkMonitor.stop();
    this.annotationBus.reset();
    this.transcriptAggregator.clear();
    this.qosTracker.reset();
    this.whiteboardScene = createEmptyWhiteboardScene();

    this.state = createInitialMeetingUiState();
    this.notifyState();
  }

  public async toggleMicrophone(micPermissionGranted: boolean = true): Promise<MediaIntentOutcome> {
    const desired: boolean = !this.state.micEnabled;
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
      this.state.errorBanner = outcome.reasonMessage;
      this.notifyState();
      return outcome;
    }

    if (outcome.effectiveValue) {
      await this.ensureMicPublished();
      if (this.roomHandle > 0 && this.micTrackSid.length > 0) {
        KernelNativeBridge.roomSetTrackMuted(this.roomHandle, this.micTrackSid, false);
      }
      if (this.micCaptureHandle > 0) {
        try { KernelNativeBridge.micCaptureSetMuted(this.micCaptureHandle, false); } catch (_) {}
      }
      this.audioFocusController.notifyMuteHint(false);
    } else {
      if (this.roomHandle > 0 && this.micTrackSid.length > 0) {
        KernelNativeBridge.roomSetTrackMuted(this.roomHandle, this.micTrackSid, true);
      }
      if (this.micCaptureHandle > 0) {
        try { KernelNativeBridge.micCaptureSetMuted(this.micCaptureHandle, true); } catch (_) {}
      }
      this.audioFocusController.notifyMuteHint(true);
    }

    this.state.micEnabled = outcome.effectiveValue;
    if (!outcome.effectiveValue) {
      this.updateLocalAudioLevelFromNative();
    }
    this.updateLocalParticipantFlags();
    this.notifyState();
    return outcome;
  }

  public async toggleCamera(cameraPermissionGranted: boolean = true): Promise<MediaIntentOutcome> {
    const desired: boolean = !this.state.cameraEnabled;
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
      this.state.errorBanner = outcome.reasonMessage;
      this.notifyState();
      return outcome;
    }

    if (outcome.effectiveValue && this.roomHandle > 0) {
      const videoCodec: string = resolvePublishVideoCodec(
        this.settings.videoCodecPreference,
        this.settings.videoEncoderMode
      );
      await this.cameraCapturer.startCaptureAndPublish(
        this.roomHandle,
        this.state.frontCamera,
        this.settings.videoQuality,
        videoCodec
      );
    } else {
      await this.cameraCapturer.stopCapture(this.roomHandle);
    }

    this.state.cameraEnabled = outcome.effectiveValue;
    this.updateLocalParticipantFlags();
    this.notifyState();
    return outcome;
  }

  public async switchCamera(): Promise<void> {
    if (!this.state.cameraEnabled || this.roomHandle <= 0) {
      return;
    }
    await this.cameraCapturer.switchCamera(this.roomHandle);
    this.state.frontCamera = this.cameraCapturer.isFrontCamera();
    this.updateLocalParticipantFlags();
    this.notifyState();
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
      const resolvedCodec: string =
        options.videoCodec !== undefined && options.videoCodec.trim().length > 0
          ? options.videoCodec.trim().toLowerCase()
          : resolvePublishVideoCodec(this.settings.videoCodecPreference, this.settings.videoEncoderMode);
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
      } catch (_) {}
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
    } catch (_err) {
    }
  }

  public pinParticipant(identity: string): void {
    const clean: string = identity.trim();
    this.state.pinnedParticipantId = this.state.pinnedParticipantId === clean ? '' : clean;
    this.applyCurrentViewportMediaPlan();
    this.notifyState();
  }

  public updateViewportPlan(
    maxVisibleVideoTiles: number,
    preferredMaxWidth: number,
    preferredMaxHeight: number,
    pinnedIdentity: string,
    visibleIdentities: Array<string>,
    layoutMode: number = this.viewportLayoutMode,
    page: number = this.viewportPage
  ): void {
    this.viewportLayoutMode = Math.max(0, layoutMode);
    this.viewportPage = Math.max(0, page);
    this.viewportMaxTiles = Math.max(1, maxVisibleVideoTiles);
    this.viewportWidth = Math.max(160, preferredMaxWidth);
    this.viewportHeight = Math.max(120, preferredMaxHeight);
    this.state.pinnedParticipantId = pinnedIdentity;
    this.viewportVisibleIdentities = visibleIdentities.slice(0);
    this.applyCurrentViewportMediaPlan();
  }

  public getViewportMediaPlanSnapshot(): NativeViewportMediaPlan {
    const visible: Array<string> = this.viewportVisibleIdentities.slice(0);
    if (visible.length === 0) {
      for (let i: number = 0; i < this.state.participants.length && visible.length < this.viewportMaxTiles; i++) {
        visible.push(this.state.participants[i].identity);
      }
    }
    return {
      maxVisibleVideoTiles: this.viewportMaxTiles,
      preferredMaxWidth: this.viewportWidth,
      preferredMaxHeight: this.viewportHeight,
      preferredFps: 24,
      pinnedIdentity: this.state.pinnedParticipantId.length > 0
        ? this.state.pinnedParticipantId
        : this.state.spotlightParticipantId,
      visibleIdentities: visible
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
    return JSON.stringify(out);
  }

  private applyCurrentViewportMediaPlan(): void {
    this.setViewportMediaPlan(this.getViewportMediaPlanSnapshot());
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
        ).catch(() => {});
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
    } catch (_) {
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
    } catch (_) {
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
    } catch (_) {
      return false;
    }
  }

  public sendModerationCommand(
    command: ModerationCommandType,
    targetIdentity: string = '',
    valueBool: boolean = true
  ): void {
    if (this.roomHandle <= 0) {
      return;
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
    KernelNativeBridge.roomPublishDataPacket(
      this.roomHandle,
      TOPIC_MODERATION,
      this.toArrayBuffer(bytes),
      true,
      []
    );
    if (
      command === ModerationCommandType.MUTE_ALL ||
      command === ModerationCommandType.UNMUTE_ALL ||
      command === ModerationCommandType.MUTE_PARTICIPANT
    ) {
      const targets: Array<string> = [];
      if (targetIdentity.length > 0) {
        targets.push(targetIdentity);
      } else {
        for (let i: number = 0; i < this.state.participants.length; i++) {
          const p = this.state.participants[i];
          if (!p.isLocal && p.identity.length > 0) {
            targets.push(p.identity);
          }
        }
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
        try { KernelNativeBridge.micCaptureAttachOfflineAsr(this.micCaptureHandle, 0, '', ''); } catch (_) {}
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
            } catch (_) {}
          }
        }
        this.speechStatusText = AppStrings.get('speech_offline_vosk');
      }
    }
    if (!started) {
      if (this.micCaptureHandle > 0) {
        try { KernelNativeBridge.micCaptureAttachOfflineAsr(this.micCaptureHandle, 0, '', ''); } catch (_) {}
      }
      this.offlineSpeech.stop();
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
        try { KernelNativeBridge.micCaptureAttachOfflineAsr(this.micCaptureHandle, 0, '', ''); } catch (_) {}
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
      if (!this.state.captionSettings.enabled) {
        return;
      }
    }

    this.speechMode = MeetingSpeechMode.STARTING;
    this.speechStatusText = AppStrings.get('speech_agent_connecting');
    this.notifyState();

    const resp: Record<string, Object> | null = await this.captionAgentCredRequester(
      this.state.meetingId,
      forceTakeover,
      cleanTarget
    );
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
        meetingId: this.state.meetingId,
        meetingNumber: this.state.meetingNumber,
        title: this.state.title,
        livekitUrl: livekitUrl,
        livekitToken: livekitToken,
        hostUserId: '',
        e2eeRequired: false
      },
      translationCfg,
      this.createRoomAgentTranslationDeliveredCallback(),
      this.createTranslationDegradedCallback(),
      () => {
        this.speechMode = MeetingSpeechMode.ROOM_AGENT;
        this.speechStatusText = AppStrings.get('speech_agent_active');
        this.state.captionSettings.enabled = true;
        this.notifyState();
      },
      (reason: string) => {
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
      try { KernelNativeBridge.micCaptureAttachOfflineAsr(this.micCaptureHandle, 0, '', ''); } catch (_) {}
    }
    this.offlineSpeech.stop();
    this.captionAgentController.stop();
    this.standaloneTranslationQueue.stop();
    this.speechEngine.stop().catch(() => {});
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
        try { KernelNativeBridge.micCaptureAttachRecorder(this.micCaptureHandle, 0); } catch (_) {}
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
        } catch (_) {}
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

  public recoverE2eeWithPassphrase(passphrase: string): NativeE2eeStatus | null {
    if (this.roomHandle <= 0 || !this.state.e2eeBackendAvailable) {
      return null;
    }
    const bytes: Uint8Array = this.encoder.encodeInto(passphrase);
    if (passphrase.trim().length === 0) return null;
    KernelNativeBridge.roomE2eeSetSharedKey(this.roomHandle, this.toArrayBuffer(bytes), 2);
    if (!this.state.e2eeEnabled) KernelNativeBridge.roomE2eeSetEnabled(this.roomHandle, true);
    const status: NativeE2eeStatus = KernelNativeBridge.roomE2eeGetStatus(this.roomHandle);
    this.state.e2eeEnabled = status.enabled;
    this.state.e2eeStatusText = 'OK';
    this.state.e2eeRecoveryNeeded = false;
    if (this.chatTransferSession !== null) {
      this.chatTransferSession.onEncryptionChanged();
    }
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
    if (this.chatTransferSession !== null) {
      this.chatTransferSession.onEncryptionChanged();
    }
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
          this.state.connected = true;
          this.state.reconnecting = false;
          this.state.reconnectAttempt = 0;
          this.state.errorBanner = '';
          if (this.meetingStartedAtMs <= 0) {
            this.meetingStartedAtMs = Date.now();
          }
          this.ensureWhiteboardConfigured(params);
          if (this.lifecycleDriver !== null) {
            this.lifecycleDriver.dispatch(
              SessionLifecycleEventType.CONNECTED,
              0,
              '',
              this.networkMonitor.getCurrentPathKind()
            );
          }
          this.applyCurrentViewportMediaPlan();
          this.recorder.rebindRoom(this.roomHandle);
          if (this.state.micEnabled) {
            this.ensureMicPublished().catch(() => {});
          }
          if (this.state.cameraEnabled && this.roomHandle > 0 && !this.cameraCapturer.isActive()) {
            const videoCodec: string = resolvePublishVideoCodec(
              this.settings.videoCodecPreference,
              this.settings.videoEncoderMode
            );
            this.cameraCapturer
              .startCaptureAndPublish(
                this.roomHandle,
                this.state.frontCamera,
                this.settings.videoQuality,
                videoCodec
              )
              .catch(() => {});
          }
          if (this.settings.copilotAutoCaptions && !this.autoCaptionTriggeredForJoin && !this.state.e2eeEnabled) {
            this.autoCaptionTriggeredForJoin = true;
            const autoLang: 'zh' | 'en' = this.settings.appLanguage === AppLanguage.EN_US ? 'en' : 'zh';
            this.setCaptionsEnabled(true, autoLang).catch(() => {});
          }
        } else if (connState === KernelConnectionState.RECONNECTING) {
          this.state.connected = false;
          this.state.reconnecting = true;
          const camSrcHandle: number = this.cameraCapturer.getVideoSourceHandle();
          if (camSrcHandle > 0) {
            try {
              KernelNativeBridge.videoSourceMuteOnReconnect(camSrcHandle);
            } catch (_vErr) {}
          }
          if (this.audioSourceHandle > 0) {
            try {
              KernelNativeBridge.audioSourceMuteOnReconnect(this.audioSourceHandle);
            } catch (_aErr) {}
          }
          if (this.lifecycleDriver !== null) {
            const snap: SessionLifecycleSnapshot = this.lifecycleDriver.dispatch(
              SessionLifecycleEventType.DISCONNECTED_RECOVERABLE,
              reason,
              message,
              this.networkMonitor.getCurrentPathKind()
            );
            this.state.reconnectAttempt = snap.attempt;
          }
        } else if (connState === KernelConnectionState.FAILED || connState === KernelConnectionState.DISCONNECTED) {
          this.state.connected = false;
          this.state.reconnecting = false;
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
            this.lifecycleDriver.dispatch(
              SessionLifecycleEventType.DISCONNECTED_FATAL,
              reason,
              message,
              this.networkMonitor.getCurrentPathKind()
            );
          }
        }
        this.notifyState();
      },

      onParticipantEvent: (
        eventType: number,
        participantIdentity: string,
        participantName: string,
        _metadata: string
      ): void => {
        if (gen !== this.currentRoomGeneration) return;
        if (eventType === 0) {
          this.upsertRemoteParticipant(participantIdentity, participantName, params.hostIdentity);
        } else if (eventType === 1) {
          this.removeRemoteParticipant(participantIdentity);
        }
        this.applyCurrentViewportMediaPlan();
        this.notifyState();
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
        this.applyRemoteTrackEvent(eventType, participantIdentity, trackSid, source, kind, muted);
        this.applyCurrentViewportMediaPlan();
        this.notifyState();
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
          this.notifyState();
        }
      },

      onDataPacket: (senderIdentity: string, topic: string, payload: ArrayBuffer): void => {
        if (gen !== this.currentRoomGeneration) return;
        if (
          topic === TOPIC_ANNOTATION_V2 ||
          topic === TOPIC_ANNOTATION_V1 ||
          topic === TOPIC_ANNOTATION
        ) {
          this.annotationBus.handleRemotePacket(
            payload,
            topic,
            this.state.activeShareParticipantId,
            this.state.activeShareTrackSid
          );
        } else if (
          (topic === TOPIC_WHITEBOARD || topic === TOPIC_WHITEBOARD_V1) &&
          this.whiteboardHandle > 0
        ) {
          const text: string = this.decoder.decodeToString(new Uint8Array(payload));
          KernelNativeBridge.whiteboardApplyRemoteJson(this.whiteboardHandle, text);
        } else if (topic === TOPIC_CONTROL || topic === 'system') {
          const ctrlEv: StreamOperateEvent | null = MeetingModerationCodec.decodeStreamOperate(
            new Uint8Array(payload),
            this.state.localIdentity
          );
          if (ctrlEv !== null) {
            this.handleControlEvent(ctrlEv, senderIdentity);
          }
        } else if (topic === TOPIC_MODERATION) {
          const text: string = this.decoder.decodeToString(new Uint8Array(payload));
          const packet: ModerationPacket | null = MeetingModerationCodec.decode(text);
          if (packet !== null) {
            this.handleModerationPacket(packet, senderIdentity);
          }
        } else if (topic.length === 0) {
          const bytes: Uint8Array = new Uint8Array(payload);
          if (bytes.byteLength > 0 && bytes[0] !== 0x7b) {
            const ctrlEv: StreamOperateEvent | null = MeetingModerationCodec.decodeStreamOperate(
              bytes,
              this.state.localIdentity
            );
            if (ctrlEv !== null) {
              this.handleControlEvent(ctrlEv, senderIdentity);
              return;
            }
          }
          const text: string = this.decoder.decodeToString(bytes);
          this.handleIncomingChatText(senderIdentity, text);
        } else if (
          topic === TOPIC_CHAT ||
          topic === 'lk.chat' ||
          topic === 'lk-chat-topic'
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
          topic === 'lk-chat-topic' ||
          topic.length === 0
        ) {
          this.handleIncomingChatText(senderIdentity, text);
        } else if (
          topic === TOPIC_ANNOTATION_V2 ||
          topic === TOPIC_ANNOTATION_V1 ||
          topic === TOPIC_ANNOTATION
        ) {
          this.annotationBus.handleRemotePacket(
            this.toArrayBuffer(this.encoder.encodeInto(text)),
            topic,
            this.state.activeShareParticipantId,
            this.state.activeShareTrackSid
          );
        } else if (
          (topic === TOPIC_WHITEBOARD || topic === TOPIC_WHITEBOARD_V1) &&
          this.whiteboardHandle > 0
        ) {
          KernelNativeBridge.whiteboardApplyRemoteJson(this.whiteboardHandle, text);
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
        if (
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
          )
        ) {
          this.notifyState();
        }
      },

      onWhiteboardSnapshot: (snapshotJson: string): void => {
        if (gen !== this.currentRoomGeneration) return;
        this.whiteboardScene = WhiteboardSnapshotParser.parse(snapshotJson, this.state.meetingId);
        this.notifyWhiteboard();
      },

      onE2eeStateChanged: (_participantIdentity: string, _trackSid: string, state: number): void => {
        if (gen !== this.currentRoomGeneration) return;
        this.state.e2eeStatusText = this.mapE2eeStateText(state);
        this.state.e2eeRecoveryNeeded = state >= 2 && state <= 5;
        if (this.chatTransferSession !== null) {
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
          this.notifyState();
        }
      }
    };
  }

  private syncMicSpeechPcmCallback(): void {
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
    } catch (_) {}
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
    const cfg: NativeAudioSourceConfig = {
      sampleRate: 48000,
      channels: 1,
      frameDurationMs: 20
    };
    const srcHandle: number = KernelNativeBridge.audioSourceCreate(cfg);
    this.audioSourceHandle = srcHandle;

    const pubOpts: NativePublishAudioOptions = {
      name: 'microphone',
      source: KernelTrackSource.MICROPHONE,
      dtx: true,
      red: true
    };
    this.micTrackSid = KernelNativeBridge.roomPublishAudioTrack(this.roomHandle, srcHandle, pubOpts);

    try {
      const micCfg: NativeMicCaptureConfig = {
        sampleRate: 48000,
        channels: 1,
        initialMuted: !this.state.micEnabled,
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
        this.micCaptureHandle = micHandle;
        KernelNativeBridge.micCaptureStart(micHandle);
        if (this.recorder.isRecording() && this.recorder.getHandle() > 0) {
          KernelNativeBridge.micCaptureAttachRecorder(micHandle, this.recorder.getHandle());
        }
        if (this.offlineSpeech.isRunning() && this.offlineSpeech.getHandle() > 0) {
          KernelNativeBridge.micCaptureAttachOfflineAsr(
            micHandle,
            this.offlineSpeech.getHandle(),
            '',
            String(this.speechMicEpoch)
          );
        }
        this.syncMicSpeechPcmCallback();
        this.startMicLevelPolling();
      }
    } catch (_) {
      // Headless targets without audio capture hardware keep published audio source handle.
    }
  }

  private async stopMicrophonePublish(): Promise<void> {
    this.stopMicLevelPolling();
    const micHandle: number = this.micCaptureHandle;
    this.micCaptureHandle = 0;
    if (micHandle > 0) {
      try { KernelNativeBridge.micCaptureSetPcm16kCallback(micHandle, null); } catch (_) {}
      try { KernelNativeBridge.micCaptureAttachOfflineAsr(micHandle, 0, '', ''); } catch (_) {}
      try { KernelNativeBridge.micCaptureAttachRecorder(micHandle, 0); } catch (_) {}
      try { KernelNativeBridge.micCaptureStop(micHandle); } catch (_) {}
      try { KernelNativeBridge.micCaptureDestroy(micHandle); } catch (_) {}
    }

    if (this.roomHandle > 0 && this.micTrackSid.length > 0) {
      try {
        KernelNativeBridge.roomUnpublishTrack(this.roomHandle, this.micTrackSid);
      } catch (_) {}
    }
    this.micTrackSid = '';

    if (this.audioSourceHandle > 0) {
      const h: number = this.audioSourceHandle;
      this.audioSourceHandle = 0;
      try {
        KernelNativeBridge.audioSourceDestroy(h);
      } catch (_) {}
    }
  }

  private ensureWhiteboardConfigured(params: MeetingJoinParams): void {
    if (this.roomHandle <= 0 || this.whiteboardHandle > 0) {
      return;
    }
    let roomSid: string = '';
    try {
      roomSid = KernelNativeBridge.roomGetSid(this.roomHandle).trim();
    } catch (_) {
      roomSid = '';
    }
    const localId: string = params.localIdentity.trim().length > 0 ? params.localIdentity.trim() : 'local';
    const authId: string = params.hostIdentity.trim().length > 0 ? params.hostIdentity.trim() : localId;
    const boardId: string = params.meetingId.trim().length > 0 ? params.meetingId.trim() : 'meeting';
    this.whiteboardHandle = KernelNativeBridge.whiteboardCreate(
      this.roomHandle,
      boardId,
      localId,
      authId,
      roomSid
    );
  }

  private refreshWhiteboardSnapshot(): void {
    if (this.whiteboardHandle <= 0) {
      return;
    }
    const jsonText: string = KernelNativeBridge.whiteboardExportSnapshotJson(this.whiteboardHandle);
    this.whiteboardScene = WhiteboardSnapshotParser.parse(jsonText, this.state.meetingId);
    this.notifyWhiteboard();
  }

  private pushChatMessage(msg: ChatMessage): void {
    this.state.chatMessages.push(msg);
    if (this.state.chatMessages.length > 500) {
      this.state.chatMessages.splice(0, this.state.chatMessages.length - 500);
    }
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
        for (let i: number = 0; i < this.state.chatMessages.length; i++) {
          if (this.state.chatMessages[i].messageId === parsed.messageId) {
            this.state.chatMessages[i].recalled = true;
            this.state.chatMessages[i].text = '';
            this.state.chatMessages[i].attachment = null;
          }
        }
        this.notifyState();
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
      const msgId: string = parsed.messageId.length > 0 ? parsed.messageId : util.generateRandomUUID(true);
      this.pushChatMessage({
        messageId: msgId,
        senderIdentity: senderIdentity,
        senderName: senderName,
        text: parsed.text,
        timestampMs: Date.now(),
        isLocal: senderIdentity === this.state.localIdentity,
        attachment: null,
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
    const msgId: string = rec !== null
      ? JsonFieldReader.str(rec, 'id', util.generateRandomUUID(true))
      : util.generateRandomUUID(true);
    const ts: number = rec !== null ? JsonFieldReader.num(rec, 'timestamp', Date.now()) : Date.now();

    this.pushChatMessage({
      messageId: msgId,
      senderIdentity: senderIdentity,
      senderName: recSenderName,
      text: bodyText,
      timestampMs: ts,
      isLocal: senderIdentity === this.state.localIdentity,
      attachment: null,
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
          isPrivate: s.isPrivate,
          recipientIdentity: s.recipientIdentity,
          recalled: false,
          transferProgress: s.status === 3 ? (pendingAsyncPersist ? 99 : 100) : s.progress,
          transferFailed: s.status === 4
        });
      }
      if (pendingAsyncPersist && s.completedBytes !== null) {
        this.finalizeInboundAttachmentAsync(s, this.currentRoomGeneration).catch(() => {});
      }
    }
    if (changed) {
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
            this.notifyState();
            break;
          }
        }
      }
    } catch (_) {
    } finally {
      this.outboundPumping = false;
    }
  }

  private makeParticipantKey(identity: string): NativeParticipantIdentityKey {
    let inc: number | undefined = this.participantIncarnations.get(identity);
    if (inc === undefined) {
      this.participantIncarnationCounter++;
      inc = this.participantIncarnationCounter;
      this.participantIncarnations.set(identity, inc);
    }
    return {
      nativeRoomGeneration: this.roomHandle > 0 ? KernelNativeBridge.roomGetSessionGeneration(this.roomHandle) : 0,
      incarnation: inc,
      sid: this.participantSids.get(identity) ?? identity,
      identity: identity
    };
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
    if (!this.isPlaceholderParticipantName(rawName)) {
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

  private isHostIdentity(identity: string): boolean {
    if (identity.length === 0) {
      return false;
    }
    if (this.state.hostIdentity.length > 0 && identity === this.state.hostIdentity) {
      return true;
    }
    for (let i: number = 0; i < this.state.participants.length; i++) {
      if (this.state.participants[i].identity === identity) {
        return this.state.participants[i].role === ParticipantRole.HOST;
      }
    }
    return false;
  }

  private handleControlEvent(ev: StreamOperateEvent, sender: string): void {
    const effectiveSender: string = sender.length > 0 ? sender : ev.operatorUserId;
    if (!this.isHostIdentity(effectiveSender)) {
      return;
    }
    if (ev.hasMicrophoneOnEntry) {
      this.state.allMutedByHost = !ev.microphoneOnEntry;
      if (!ev.microphoneOnEntry && this.state.localRole === ParticipantRole.ATTENDEE && this.state.micEnabled) {
        this.toggleMicrophone(true).catch(() => {});
      }
    }
    if (ev.hasCameraOnEntry && !ev.cameraOnEntry && this.state.localRole === ParticipantRole.ATTENDEE && this.state.cameraEnabled) {
      this.toggleCamera(true).catch(() => {});
    }
    this.notifyState();
  }

  private handleModerationPacket(packet: ModerationPacket, sender: string): void {
    const senderIsHost: boolean = this.isHostIdentity(sender.length > 0 ? sender : packet.senderIdentity);
    if (packet.command === ModerationCommandType.MUTE_ALL) {
      if (!senderIsHost) return;
      this.state.allMutedByHost = true;
      if (this.state.localRole === ParticipantRole.ATTENDEE && this.state.micEnabled) {
        this.toggleMicrophone(true).catch(() => {});
      }
    } else if (packet.command === ModerationCommandType.UNMUTE_ALL) {
      if (!senderIsHost) return;
      this.state.allMutedByHost = false;
    } else if (
      packet.command === ModerationCommandType.MUTE_PARTICIPANT &&
      packet.targetIdentity === this.state.localIdentity
    ) {
      if (!senderIsHost) return;
      if (this.state.micEnabled) {
        this.toggleMicrophone(true).catch(() => {});
      }
    } else if (packet.command === ModerationCommandType.SPOTLIGHT) {
      if (!senderIsHost) return;
      this.state.spotlightParticipantId = packet.targetIdentity;
    } else if (packet.command === ModerationCommandType.LOWER_HAND) {
      const target: string = packet.targetIdentity;
      if (target.length === 0 || target === this.state.localIdentity) {
        this.state.handRaised = false;
      }
      for (let i: number = 0; i < this.state.participants.length; i++) {
        const p: ParticipantUiState = this.state.participants[i];
        if (target.length === 0 || p.identity === target) {
          p.handRaised = false;
        }
      }
    } else if (packet.command === ModerationCommandType.RAISE_HAND) {
      const who: string = sender.length > 0 ? sender : packet.senderIdentity;
      for (let i: number = 0; i < this.state.participants.length; i++) {
        if (this.state.participants[i].identity === who) {
          this.state.participants[i].handRaised = packet.valueBool;
        }
      }
    } else if (
      packet.command === ModerationCommandType.REMOVE_PARTICIPANT &&
      packet.targetIdentity === this.state.localIdentity
    ) {
      if (!senderIsHost) return;
      const notice: string = MeetingDisconnectNotice.format(MeetingDisconnectReason.REMOVED_BY_HOST, '');
      if (this.disconnectNoticeListener !== null) {
        this.disconnectNoticeListener(MeetingDisconnectReason.REMOVED_BY_HOST, notice);
      }
      this.leaveMeeting('removed_by_host').catch(() => {});
      return;
    } else if (packet.command === ModerationCommandType.END_MEETING_FOR_ALL) {
      if (!senderIsHost) return;
      const notice: string = MeetingDisconnectNotice.format(MeetingDisconnectReason.HOST_ENDED, '');
      if (this.disconnectNoticeListener !== null) {
        this.disconnectNoticeListener(MeetingDisconnectReason.HOST_ENDED, notice);
      }
      this.leaveMeeting('host_ended').catch(() => {});
      return;
    }
    this.notifyState();
  }

  private upsertRemoteParticipant(identity: string, displayName: string, hostIdentity: string): void {
    const resolvedName: string = this.resolveEffectiveRemoteName(identity, displayName);
    for (let i: number = 0; i < this.state.participants.length; i++) {
      if (this.state.participants[i].identity === identity) {
        if (!this.isPlaceholderParticipantName(displayName) || this.isPlaceholderParticipantName(this.state.participants[i].displayName)) {
          this.state.participants[i].displayName = resolvedName;
        }
        return;
      }
    }
    this.state.participants.push({
      identity: identity,
      displayName: resolvedName,
      faceUrl: '',
      role: identity === hostIdentity ? ParticipantRole.HOST : ParticipantRole.ATTENDEE,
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
      joinedAtMs: Date.now()
    });
  }

  private removeRemoteParticipant(identity: string): void {
    this.state.participants = this.state.participants.filter(
      (p: ParticipantUiState) => p.identity !== identity
    );
    if (this.state.activeShareParticipantId === identity) {
      this.state.activeShareParticipantId = '';
      this.state.activeShareTrackSid = '';
    }
  }

  private applyRemoteTrackEvent(
    eventType: number,
    identity: string,
    trackSid: string,
    source: number,
    kind: number,
    muted: boolean
  ): void {
    const active: boolean = eventType === 0 && !muted;
    for (let i: number = 0; i < this.state.participants.length; i++) {
      const p: ParticipantUiState = this.state.participants[i];
      if (p.identity !== identity) {
        continue;
      }
      if (kind === KernelTrackKind.AUDIO && source !== KernelTrackSource.SCREEN_SHARE_AUDIO) {
        p.micMuted = !active;
      } else if (kind === KernelTrackKind.VIDEO && source === KernelTrackSource.SCREEN_SHARE) {
        if (eventType !== 0 && p.screenShareTrackSid !== trackSid) return;
        p.screenShareEnabled = eventType === 0;
        p.screenShareTrackSid = eventType === 0 ? trackSid : '';
        if (eventType === 0) {
          this.state.activeShareParticipantId = identity;
          this.state.activeShareTrackSid = trackSid;
          this.annotationBus.setActiveShareScope(identity, trackSid);
        } else if (this.state.activeShareParticipantId === identity) {
          this.state.activeShareParticipantId = '';
          this.state.activeShareTrackSid = '';
          this.annotationBus.setActiveShareScope('', '');
        }
      } else if (kind === KernelTrackKind.VIDEO) {
        if (eventType !== 0 && p.cameraTrackSid !== trackSid) return;
        p.cameraEnabled = active;
        p.cameraTrackSid = eventType === 0 ? trackSid : '';
      }
      break;
    }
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
      } catch (_) {
        level = 0;
      }
    }
    const speaking: boolean = this.state.micEnabled && level >= 0.04;
    let changed: boolean = false;
    for (let i: number = 0; i < this.state.participants.length; i++) {
      const p: ParticipantUiState = this.state.participants[i];
      if (p.isLocal) {
        if (Math.abs(p.audioLevel - level) >= 0.03 || p.isSpeaking !== speaking) {
          p.audioLevel = level;
          p.isSpeaking = speaking;
          changed = true;
        }
        break;
      }
    }
    if (changed) {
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
      if (room <= 0 || this.samplingRoom === room) {
        return;
      }
      this.samplingRoom = room;
      try {
        const snap: QosMetricsSnapshot = await this.qosTracker.sampleRoom(room);
        if (this.roomHandle !== room || this.qosPollTimerId < 0) return;
        for (let i: number = 0; i < this.qosListeners.length; i++) {
          this.qosListeners[i](snap);
        }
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
      } catch (_) {
      } finally {
        if (this.samplingRoom === room) this.samplingRoom = 0;
      }
    }, 2000);
  }

  private stopQosPolling(): void {
    if (this.qosPollTimerId >= 0) {
      clearInterval(this.qosPollTimerId);
      this.qosPollTimerId = -1;
    }
  }

  private notifyState(): void {
    const snapshot: MeetingUiState = cloneMeetingUiState(this.state);
    for (let i: number = 0; i < this.stateListeners.length; i++) {
      this.stateListeners[i](snapshot);
    }
  }

  private notifyWhiteboard(): void {
    for (let i: number = 0; i < this.whiteboardListeners.length; i++) {
      this.whiteboardListeners[i](this.whiteboardScene);
    }
  }
}
