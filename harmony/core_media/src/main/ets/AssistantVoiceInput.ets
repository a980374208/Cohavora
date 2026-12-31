// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { abilityAccessCtrl, bundleManager, common, Permissions } from '@kit.AbilityKit';
import { audio } from '@kit.AudioKit';
import { speechRecognizer } from '@kit.CoreSpeechKit';
import { http } from '@kit.NetworkKit';
import { util } from '@kit.ArkTS';
import { CohavoraLogger } from 'core_kernel';
import {
  AiVoiceInputMode,
  AppStrings,
  VoiceInputPhase,
  VoiceInputTarget,
  VoiceInputUiState
} from 'core_model';
import { AiModelCapabilitiesResolver, toHttpEquivalentUriString } from './AiModelCapabilities';
import { CoreMediaStrings } from './CoreMediaStrings';
import { DictationVadOutcome, DictationVadSegmenter, SpeechEngine } from './SpeechEngine';
import { SpeechProbeAudio } from './SpeechProbeAudio';
import {
  SpeechModelClass,
  SpeechModelClassification,
  SpeechTranscriptionResult,
  SpeechWireProtocol,
  StreamingSpeechCallbacks,
  StreamingSpeechConfig,
  StreamingSpeechPlan,
  StreamingSpeechPlanner,
  StreamingSpeechProtocol,
  StreamingSpeechResult,
  StreamingSpeechSession,
  SystemSpeechCapabilityStatus,
  VoiceSpeechSupport,
  probeWebSocketEndpoint
} from './StreamingSpeechClient';

export {
  VoiceSpeechSupport as VoiceInputSupport,
  SpeechModelClass,
  SpeechModelClassification,
  SpeechWireProtocol,
  StreamingSpeechProtocol,
  StreamingSpeechPlan,
  StreamingSpeechPlanner,
  StreamingSpeechSession,
  SystemSpeechCapabilityStatus,
  probeWebSocketEndpoint
};

export interface AssistantVoiceStartOptions {
  target: VoiceInputTarget;
  mode: AiVoiceInputMode;
  endpoint: string;
  customSpeechEndpoint?: string;
  apiKey: string;
  customSpeechModel?: string;
  customSpeechApiKey?: string;
  inMeeting: boolean;
  meetingMicActive: boolean;
  e2eeEnabled: boolean;
  languageTag?: string;
  vadAutoSegment?: boolean;
  vadThresholdDb?: number;
  vadSilenceCommitMs?: number;
  language?: string;
  prompt?: string;
  customHeaders?: Record<string, string>;
  connectTimeoutMs?: number;
  idleTimeoutMs?: number;
  allowCleartextHttp?: boolean;
}

export type MeetingPcmTapCallback = (pcm16k: ArrayBuffer) => void;
export type MeetingPcmTapBinder = (tap: MeetingPcmTapCallback | null) => void;
export type VoiceInputStateListener = (state: VoiceInputUiState) => void;

const SAMPLE_RATE_HZ: number = VoiceSpeechSupport.SAMPLE_RATE_HZ;
const MAX_RECORD_SECONDS: number = VoiceSpeechSupport.MAX_RECORD_SECONDS;
const MAX_PCM_SAMPLES: number = VoiceSpeechSupport.MAX_PCM_SAMPLES;
const MAX_PCM_BYTES: number = MAX_PCM_SAMPLES * 2;
const MIN_SPEECH_BYTES: number = VoiceSpeechSupport.MIN_SPEECH_SAMPLES * 2;
const MAX_QUEUED_VAD_SEGMENTS: number = 16;
const CORE_SPEECH_ERR_MAX_LENGTH: number = 1002200003;
const CORE_SPEECH_ERR_NO_SPEECH: number = 1002200010;
const SYSTEM_STOP_TIMEOUT_MS: number = 2500;
const MAX_DICTATION_DURATION_MS: number = MAX_RECORD_SECONDS * 1000;
const LOG_TAG: string = 'AssistantVoiceInput';
const MICROPHONE_PERMISSION: Permissions = 'ohos.permission.MICROPHONE';

function extractHostForCheck(rawUrl: string): string {
  const equiv: string = toHttpEquivalentUriString(rawUrl.trim());
  const schemeIdx: number = equiv.indexOf('://');
  if (schemeIdx < 0) {
    return '';
  }
  const start: number = schemeIdx + 3;
  const slashIdx: number = equiv.indexOf('/', start);
  const queryIdx: number = equiv.indexOf('?', start);
  let end: number = equiv.length;
  if (slashIdx >= 0) {
    end = Math.min(end, slashIdx);
  }
  if (queryIdx >= 0) {
    end = Math.min(end, queryIdx);
  }
  const authority: string = equiv.substring(start, end);
  if (authority.startsWith('[')) {
    const closeIdx: number = authority.indexOf(']');
    return closeIdx > 1 ? authority.substring(0, closeIdx + 1).toLowerCase() : '';
  }
  const colonIdx: number = authority.indexOf(':');
  return (colonIdx >= 0 ? authority.substring(0, colonIdx) : authority).toLowerCase();
}

function isCloudKeyValid(apiKey: string, isLoopback: boolean): boolean {
  const clean: string = apiKey.trim();
  if (clean.length === 0) {
    return isLoopback;
  }
  for (let i: number = 0; i < clean.length; i++) {
    const code: number = clean.charCodeAt(i);
    if (code <= 0x20 || code === 0x7F) {
      return false;
    }
  }
  return true;
}

function computePcm16LeNormalizedLevel(bytes: Uint8Array): number {
  const count: number = Math.floor(bytes.byteLength / 2);
  if (count <= 0) {
    return 0;
  }
  const rms: number = StreamingSpeechSession.computeLePcm16Rms(bytes);
  if (rms <= 0.0001) {
    return 0;
  }
  const db: number = 20 * Math.log10(rms);
  const norm: number = (db + 55) / 45;
  return Math.max(0, Math.min(1, norm));
}

function createInitialVoiceUiState(): VoiceInputUiState {
  return {
    phase: VoiceInputPhase.IDLE,
    target: '',
    partialText: '',
    audioLevel: 0,
    backendLabel: '',
    errorMessage: '',
    committedSeq: 0,
    committedText: '',
    committedTarget: ''
  };
}

export class AssistantVoiceInputController {
  private context: common.Context | null = null;
  private bindMeetingPcmTap: MeetingPcmTapBinder | null = null;
  private listeners: Array<VoiceInputStateListener> = [];
  private uiState: VoiceInputUiState = createInitialVoiceUiState();

  private sessionGen: number = 0;
  private activeTarget: VoiceInputTarget | '' = '';
  private usingCloudBackend: boolean = false;
  private activeEndpoint: string = '';
  private activeApiKey: string = '';
  private activeSpeechModel: string = '';
  private activeLanguageTag: string = 'zh-CN';
  private activeSpeechLanguage: string = 'auto';
  private activeSpeechPrompt: string = '';
  private activeVadThresholdDb: number = -42;
  private activeVadSilenceCommitMs: number = 600;
  private activeCustomHeaders: Record<string, string> = {};
  private activeConnectTimeoutMs: number = 10000;
  private activeIdleTimeoutMs: number = 30000;
  private activeUsedCustomEndpoint: boolean = false;
  private activeAllowCleartextHttp: boolean = false;

  private activeStreamingSession: StreamingSpeechSession | null = null;
  private streamingCommittedAny: boolean = false;
  private streamingFinishRequested: boolean = false;
  private streamingHadPcm: boolean = false;

  private coreEngine: speechRecognizer.SpeechRecognitionEngine | null = null;
  private coreSessionId: string = '';
  private coreCaptureEnding: boolean = false;
  private coreStopRequested: boolean = false;
  private coreCommittedAny: boolean = false;
  private corePendingBytes: Uint8Array = new Uint8Array(0);
  private stopTimeoutTimerId: number = -1;

  private maxDurationTimerId: number = -1;
  private capturer: audio.AudioCapturer | null = null;
  private captureRelease: Promise<void> | null = null;
  private recordingActive: boolean = false;
  private activeTapAttached: boolean = false;
  private smoothedAudioLevel: number = 0;
  private totalCapturedBytes: number = 0;

  private pcmChunks: Array<Uint8Array> = [];
  private pcmBufferedBytes: number = 0;
  private activeVadAutoSegment: boolean = true;
  private vadSegmenter: DictationVadSegmenter | null = null;
  private queuedVadPcms: Array<Uint8Array> = [];
  private vadUploading: boolean = false;
  private vadStopPending: boolean = false;
  private vadCommittedAny: boolean = false;
  private activeHttpReq: http.HttpRequest | null = null;

  private readonly onCapturerReadData = (buf: ArrayBuffer): void => {
    this.handleCapturedPcm16k(buf, this.sessionGen);
  };

  private readonly onMeetingTapFrame = (buf: ArrayBuffer): void => {
    this.handleCapturedPcm16k(buf, this.sessionGen);
  };

  constructor(context?: common.Context, bindMeetingPcmTap?: MeetingPcmTapBinder) {
    if (context !== undefined) {
      this.context = context;
    }
    if (bindMeetingPcmTap !== undefined) {
      this.bindMeetingPcmTap = bindMeetingPcmTap;
    }
  }

  public setAbilityContext(context: common.Context | null): void {
    this.context = context;
  }

  public setMeetingPcmTapBinder(binder: MeetingPcmTapBinder | null): void {
    if (this.activeTapAttached && this.bindMeetingPcmTap !== null) {
      try {
        this.bindMeetingPcmTap(null);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'setMeetingPcmTapBinder.unbind', CohavoraLogger.formatSafeError(err as Object));
      }
      this.activeTapAttached = false;
    }
    this.bindMeetingPcmTap = binder;
  }

  public getState(): VoiceInputUiState {
    return this.cloneState(this.uiState);
  }

  public subscribe(listener: VoiceInputStateListener): () => void {
    if (this.listeners.indexOf(listener) < 0) {
      this.listeners.push(listener);
    }
    try {
      listener(this.getState());
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'subscribe.initialNotify', err as Object);
    }
    return () => {
      const idx: number = this.listeners.indexOf(listener);
      if (idx >= 0) {
        this.listeners.splice(idx, 1);
      }
    };
  }

  public checkMicrophonePermission(): boolean {
    try {
      const appInfo: bundleManager.ApplicationInfo = bundleManager.getBundleInfoForSelfSync(
        bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_APPLICATION
      ).appInfo;
      const atManager: abilityAccessCtrl.AtManager = abilityAccessCtrl.createAtManager();
      const status: abilityAccessCtrl.GrantStatus = atManager.checkAccessTokenSync(
        appInfo.accessTokenId,
        MICROPHONE_PERMISSION
      );
      return status === abilityAccessCtrl.GrantStatus.PERMISSION_GRANTED;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'checkMicrophonePermission', err as Object);
      return false;
    }
  }

  public async ensureMicrophonePermission(): Promise<boolean> {
    if (this.checkMicrophonePermission()) {
      return true;
    }
    if (this.context === null) {
      return false;
    }
    try {
      const atManager: abilityAccessCtrl.AtManager = abilityAccessCtrl.createAtManager();
      const res = await atManager.requestPermissionsFromUser(
        this.context as common.UIAbilityContext,
        [MICROPHONE_PERMISSION]
      );
      return res.authResults.length > 0 && res.authResults[0] === 0;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'ensureMicrophonePermission', err as Object);
      return false;
    }
  }

  public async start(options: AssistantVoiceStartOptions): Promise<void> {
    await this.cancelInternal(true);
    this.sessionGen += 1;
    const gen: number = this.sessionGen;
    const target: VoiceInputTarget = options.target;

    this.activeTarget = target;
    this.activeLanguageTag = (options.languageTag ?? '').trim().length > 0
      ? (options.languageTag ?? '').trim()
      : 'zh-CN';
    const rawSpeechLang: string = (options.language ?? '').trim();
    this.activeSpeechLanguage = rawSpeechLang.length > 0 ? rawSpeechLang : 'auto';
    this.activeSpeechPrompt = (options.prompt ?? '').trim().slice(0, 1024);
    this.activeVadThresholdDb = Math.max(-80, Math.min(-5, Math.floor(options.vadThresholdDb ?? -42)));
    this.activeVadSilenceCommitMs = Math.max(50, Math.min(10000, Math.floor(options.vadSilenceCommitMs ?? 600)));
    this.activeCustomHeaders = AiModelCapabilitiesResolver.validateAndSanitizeCustomHeaders(options.customHeaders);
    this.activeConnectTimeoutMs = Math.max(1000, Math.min(120000, Math.floor(options.connectTimeoutMs ?? 10000)));
    this.activeIdleTimeoutMs = Math.max(5000, Math.min(600000, Math.floor(options.idleTimeoutMs ?? 30000)));
    this.activeAllowCleartextHttp = options.allowCleartextHttp === true;

    const customEp: string = (options.customSpeechEndpoint ?? '').trim();
    const usedCustomEndpoint: boolean = customEp.length > 0;
    const effectiveEndpoint: string = usedCustomEndpoint ? customEp : options.endpoint.trim();
    const customKey: string = (options.customSpeechApiKey ?? '').trim();
    const cleanKey: string = customKey.length > 0 ? customKey : options.apiKey.trim();
    const customModel: string = (options.customSpeechModel ?? '').trim();

    let speechPlan: StreamingSpeechPlan | null = null;
    try {
      if (effectiveEndpoint.length > 0) {
        speechPlan = VoiceSpeechSupport.resolveSpeechEndpointPlan(
          effectiveEndpoint,
          customModel,
          usedCustomEndpoint,
          this.activeAllowCleartextHttp
        );
      }
    } catch (_) {
      speechPlan = null;
    }

    const host: string = speechPlan !== null ? extractHostForCheck(speechPlan.resolvedUrl) : '';
    const isLoopback: boolean = host.length > 0 && AiModelCapabilitiesResolver.isLoopbackHost(host);
    const cloudKeyValid: boolean = !(options.inMeeting && options.e2eeEnabled) &&
      speechPlan !== null &&
      speechPlan.unsupportedReason.length === 0 &&
      isCloudKeyValid(cleanKey, isLoopback);

    const effectiveLangForSystem: string = this.activeSpeechLanguage.toLowerCase() !== 'auto'
      ? this.activeSpeechLanguage
      : this.activeLanguageTag;
    const sysCap: SystemSpeechCapabilityStatus = VoiceSpeechSupport.probeSystemSpeechCapability(
      effectiveLangForSystem
    );
    const sysAvailable: boolean = sysCap !== SystemSpeechCapabilityStatus.UNAVAILABLE;
    const micBusyInMeeting: boolean = options.inMeeting && options.meetingMicActive;
    const vadAutoSegment: boolean = options.vadAutoSegment !== false;

    if (options.mode === AiVoiceInputMode.SYSTEM) {
      if (!sysAvailable) {
        this.setError(target, this.buildSystemUnavailableMessage(effectiveLangForSystem));
        return;
      }
      if (micBusyInMeeting) {
        this.setError(target, AppStrings.get('copilot_voice_mic_busy_in_meeting'));
        return;
      }
      const granted: boolean = await this.ensureMicrophonePermission();
      if (this.sessionGen !== gen) {
        return;
      }
      if (!granted) {
        this.setError(target, AppStrings.get('copilot_voice_permission_denied'));
        return;
      }
      await this.startSystemRecognizer(gen, target);
      return;
    }

    if (options.mode === AiVoiceInputMode.CLOUD) {
      if (options.inMeeting && options.e2eeEnabled) {
        this.setError(target, AppStrings.get('copilot_voice_e2ee_cloud_blocked'));
        return;
      }
      if (speechPlan !== null && speechPlan.unsupportedReason.length > 0) {
        this.setError(target, speechPlan.unsupportedReason);
        return;
      }
      if (!cloudKeyValid || speechPlan === null) {
        this.setError(target, AppStrings.get('copilot_voice_not_configured'));
        return;
      }
      if (!micBusyInMeeting) {
        const granted: boolean = await this.ensureMicrophonePermission();
        if (this.sessionGen !== gen) {
          return;
        }
        if (!granted) {
          this.setError(target, AppStrings.get('copilot_voice_permission_denied'));
          return;
        }
      }
      await this.startCloudRecording(
        gen,
        target,
        effectiveEndpoint,
        cleanKey,
        speechPlan,
        micBusyInMeeting,
        vadAutoSegment,
        usedCustomEndpoint
      );
      return;
    }

    // Auto mode: Harmony prioritizes Cloud Streaming/Segmented first, then System Offline fallback.
    if (cloudKeyValid && speechPlan !== null) {
      if (!micBusyInMeeting) {
        const granted: boolean = await this.ensureMicrophonePermission();
        if (this.sessionGen !== gen) {
          return;
        }
        if (!granted) {
          this.setError(target, AppStrings.get('copilot_voice_permission_denied'));
          return;
        }
      }
      await this.startCloudRecording(
        gen,
        target,
        effectiveEndpoint,
        cleanKey,
        speechPlan,
        micBusyInMeeting,
        vadAutoSegment,
        usedCustomEndpoint
      );
      return;
    }

    if (sysAvailable && !micBusyInMeeting) {
      const granted: boolean = await this.ensureMicrophonePermission();
      if (this.sessionGen !== gen) {
        return;
      }
      if (!granted) {
        this.setError(target, AppStrings.get('copilot_voice_permission_denied'));
        return;
      }
      await this.startSystemRecognizer(gen, target);
      return;
    }

    if (speechPlan !== null && speechPlan.unsupportedReason.length > 0) {
      this.setError(target, speechPlan.unsupportedReason);
    } else if (options.inMeeting && options.e2eeEnabled) {
      this.setError(target, AppStrings.get('copilot_voice_e2ee_cloud_blocked'));
    } else if (micBusyInMeeting && sysAvailable) {
      this.setError(target, AppStrings.get('copilot_voice_mic_busy_in_meeting'));
    } else {
      this.setError(target, AppStrings.get('copilot_voice_not_configured'));
    }
  }

  public pushMeetingPcm16k(
    pcmBuffer: ArrayBuffer,
    sourceRate: number = SAMPLE_RATE_HZ,
    sourceChannels: number = 1
  ): void {
    if (!this.recordingActive || !this.usingCloudBackend) {
      return;
    }
    if (pcmBuffer.byteLength < 2) {
      return;
    }
    if (sourceRate === SAMPLE_RATE_HZ && sourceChannels === 1) {
      this.handleCapturedPcm16k(pcmBuffer, this.sessionGen);
      return;
    }
    const rawView: Uint8Array = new Uint8Array(pcmBuffer);
    const sampleCount: number = Math.floor(rawView.byteLength / 2);
    const samples: Int16Array = new Int16Array(sampleCount);
    for (let i: number = 0; i < sampleCount; i++) {
      const lo: number = rawView[i * 2] & 0xFF;
      const hi: number = rawView[i * 2 + 1] & 0xFF;
      let val: number = lo | (hi << 8);
      if ((val & 0x8000) !== 0) {
        val -= 0x10000;
      }
      samples[i] = val;
    }
    const downsampled: Int16Array = VoiceSpeechSupport.downsampleTo16kMono(samples, sourceRate, sourceChannels);
    if (downsampled.length === 0) {
      return;
    }
    const leBytes: Uint8Array = StreamingSpeechSession.pcm16ToLeBytes(downsampled);
    this.handleCapturedPcm16k(
      leBytes.buffer.slice(leBytes.byteOffset, leBytes.byteOffset + leBytes.byteLength),
      this.sessionGen
    );
  }

  public async stop(): Promise<void> {
    if (this.uiState.phase !== VoiceInputPhase.LISTENING) {
      return;
    }
    const gen: number = this.sessionGen;
    if (!this.usingCloudBackend) {
      await this.finishSystemRecognizer(gen);
      return;
    }
    this.clearMaxDurationTimer();
    await this.stopCaptureSources();
    if (this.sessionGen === gen) await this.finishCloudRecording(gen);
  }

  public async cancel(): Promise<void> {
    await this.cancelInternal(true);
  }

  public onAppBackgrounded(): void {
    if (this.uiState.phase === VoiceInputPhase.LISTENING) {
      this.stop().catch((err: Object): void => {
        CohavoraLogger.warn(LOG_TAG, 'onAppBackgrounded.stop', err);
      });
    } else if (this.recordingActive || this.capturer !== null || this.activeTapAttached) {
      this.stopCaptureSources().catch((err: Object): void => {
        CohavoraLogger.warn(LOG_TAG, 'onAppBackgrounded.stopCapture', err);
      });
    }
  }

  public reportPermissionDenied(target: VoiceInputTarget): void {
    this.setError(target, AppStrings.get('copilot_voice_permission_denied'));
  }

  public clearError(): void {
    if (this.uiState.errorMessage.length === 0) {
      return;
    }
    const next: VoiceInputUiState = this.cloneState(this.uiState);
    next.errorMessage = '';
    this.updateState(next);
  }

  public async release(): Promise<void> {
    await this.cancelInternal(true);
    this.listeners = [];
  }

  private buildSystemUnavailableMessage(lang: string): string {
    const norm: string = VoiceSpeechSupport.normalizeSpeechLanguage(lang);
    if (norm.length > 0 && norm !== 'zh') {
      return CoreMediaStrings.voiceSystemZhOnly();
    }
    return AppStrings.get('copilot_voice_system_unavailable');
  }

  private async startSystemRecognizer(gen: number, target: VoiceInputTarget): Promise<void> {
    this.usingCloudBackend = false;
    this.coreCaptureEnding = false;
    this.coreStopRequested = false;
    this.coreCommittedAny = false;
    this.corePendingBytes = new Uint8Array(0);
    this.totalCapturedBytes = 0;
    this.smoothedAudioLevel = 0;

    const sessionId: string = util.generateRandomUUID(true);
    this.coreSessionId = sessionId;

    const extra: Record<string, Object> = {};
    extra['locate'] = 'CN';
    extra['recognizerMode'] = 'long';

    let createdEngine: speechRecognizer.SpeechRecognitionEngine | null = null;
    try {
      createdEngine = await SpeechEngine.enqueueCoreSpeechLifecycle(
        async (): Promise<speechRecognizer.SpeechRecognitionEngine | null> => {
          if (this.sessionGen !== gen) {
            return null;
          }
          const eng: speechRecognizer.SpeechRecognitionEngine = await speechRecognizer.createEngine({
            language: 'zh-CN',
            online: 1,
            extraParams: extra
          });
          if (this.sessionGen !== gen) {
            try {
              eng.shutdown();
            } catch (err) {
              CohavoraLogger.debug(LOG_TAG, 'startSystemRecognizer.staleShutdown', CohavoraLogger.formatSafeError(err as Object));
            }
            return null;
          }
          SpeechEngine.adjustCoreSpeechBusy(1);
          return eng;
        }
      );
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'startSystemRecognizer.createEngine', err as Object);
      createdEngine = null;
    }

    if (this.sessionGen !== gen) {
      return;
    }
    if (createdEngine === null) {
      VoiceSpeechSupport.markSystemSpeechUnavailable();
      this.setError(target, AppStrings.get('copilot_voice_system_unavailable'));
      return;
    }

    this.coreEngine = createdEngine;

    const listener: speechRecognizer.RecognitionListener = {
      onStart: (_sid: string, _eventMessage: string): void => {
      },
      onEvent: (_sid: string, _eventCode: number, _eventMessage: string): void => {
      },
      onResult: (sid: string, result: speechRecognizer.SpeechRecognitionResult): void => {
        if (this.sessionGen !== gen || this.coreSessionId !== sid) {
          return;
        }
        const clean: string = VoiceSpeechSupport.sanitizeRecognizedText(result.result);
        if (clean.length === 0) {
          return;
        }
        if (result.isFinal || result.isLast) {
          this.coreCommittedAny = true;
          if (this.coreStopRequested) {
            this.clearStopTimeout();
            this.commitResult(target, clean);
            this.destroySystemRecognizer().catch((err: Object): void => {
              CohavoraLogger.warn(LOG_TAG, 'core.onResult.destroyRecognizer', err);
            });
          } else {
            this.commitSegmentKeepPhase(target, clean);
          }
        } else {
          const next: VoiceInputUiState = this.cloneState(this.uiState);
          next.partialText = clean;
          this.updateState(next);
        }
      },
      onComplete: (sid: string, _eventMessage: string): void => {
        if (this.sessionGen !== gen || this.coreSessionId !== sid) {
          return;
        }
        if (this.coreStopRequested) {
          this.clearStopTimeout();
          const leftover: string = this.uiState.partialText.trim();
          this.destroySystemRecognizer().catch((err: Object): void => {
            CohavoraLogger.warn(LOG_TAG, 'core.onComplete.destroyRecognizer', err);
          });
          if (leftover.length > 0) {
            this.commitResult(target, leftover);
          } else if (this.coreCommittedAny) {
            this.resetToIdle();
          } else {
            this.setError(target, AppStrings.get('copilot_voice_no_speech_detected'));
          }
          return;
        }
        // The OS may end the recognition window without a manual stop.
        const leftover: string = this.uiState.partialText.trim();
        if (leftover.length > 0) {
          this.coreCommittedAny = true;
          this.commitSegmentKeepPhase(target, leftover);
        }
        this.finishSystemRecognizer(gen).catch((err: Object): void => {
          CohavoraLogger.warn(LOG_TAG, 'core.onComplete.finishRecognizer', err);
        });
      },
      onError: (sid: string, errorCode: number, errorMessage: string): void => {
        if (this.sessionGen !== gen || this.coreSessionId !== sid) {
          return;
        }
        if (errorCode === CORE_SPEECH_ERR_MAX_LENGTH) {
          const leftover: string = this.uiState.partialText.trim();
          if (leftover.length > 0) {
            this.coreCommittedAny = true;
            this.commitSegmentKeepPhase(target, leftover);
          }
          this.finishSystemRecognizer(gen).catch((err: Object): void => {
            CohavoraLogger.warn(LOG_TAG, 'core.onError.maxLenFinish', err);
          });
          return;
        }
        this.clearStopTimeout();
        this.stopCaptureSources().catch((err: Object): void => {
          CohavoraLogger.warn(LOG_TAG, 'core.onError.stopCapture', err);
        });
        this.destroySystemRecognizer().catch((err: Object): void => {
          CohavoraLogger.warn(LOG_TAG, 'core.onError.destroyRecognizer', err);
        });
        const curPartial: string = this.uiState.partialText.trim();
        if (curPartial.length > 0) {
          this.commitResult(target, curPartial);
        } else if (this.coreCommittedAny) {
          this.resetToIdle();
        } else if (errorCode === CORE_SPEECH_ERR_NO_SPEECH) {
          this.setError(target, AppStrings.get('copilot_voice_no_speech_detected'));
        } else {
          const safeMsg: string = errorMessage.trim().length > 0
            ? errorMessage.trim()
            : CoreMediaStrings.voiceSystemFailed(errorCode);
          this.setError(target, safeMsg);
        }
      }
    };

    try {
      createdEngine.setListener(listener);
      const audioInfo: speechRecognizer.AudioInfo = {
        audioType: 'pcm',
        sampleRate: SAMPLE_RATE_HZ,
        soundChannel: 1,
        sampleBit: 16
      };
      const startExtra: Record<string, Object> = {};
      startExtra['recognitionMode'] = 0;
      startExtra['vadBegin'] = 2000;
      startExtra['vadEnd'] = 3000;
      startExtra['maxAudioDuration'] = MAX_DICTATION_DURATION_MS;

      createdEngine.startListening({
        sessionId: sessionId,
        audioInfo: audioInfo,
        extraParams: startExtra
      });
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'startSystemRecognizer.startListening', err as Object);
      await this.destroySystemRecognizer();
      this.setError(target, AppStrings.get('copilot_voice_system_unavailable'));
      return;
    }

    if (this.coreCaptureEnding || this.coreSessionId !== sessionId) return;
    const capStarted: boolean = await this.startStandaloneAudioCapturer(gen);
    if (this.sessionGen !== gen || this.coreCaptureEnding || this.coreSessionId !== sessionId) {
      return;
    }
    if (!capStarted) {
      await this.destroySystemRecognizer();
      this.setError(
        target,
        CoreMediaStrings.voiceMicStartFailed()
      );
      return;
    }

    this.armMaxDurationTimer(gen);
    this.updateState({
      phase: VoiceInputPhase.LISTENING,
      target: target,
      partialText: '',
      audioLevel: 0,
      backendLabel: AppStrings.get('copilot_voice_backend_system'),
      errorMessage: '',
      committedSeq: this.uiState.committedSeq,
      committedText: this.uiState.committedText,
      committedTarget: this.uiState.committedTarget
    });
  }

  private async finishSystemRecognizer(gen: number): Promise<void> {
    if (this.sessionGen !== gen || this.coreCaptureEnding) return;
    this.coreCaptureEnding = true;
    this.clearMaxDurationTimer();
    const eng: speechRecognizer.SpeechRecognitionEngine | null = this.coreEngine;
    const sid: string = this.coreSessionId;
    await this.stopCaptureSources();
    if (this.sessionGen !== gen || this.coreEngine !== eng || this.coreSessionId !== sid) return;
    this.coreStopRequested = true;
    if (eng === null || sid.length === 0) {
      this.resetToIdle();
      return;
    }

    const next: VoiceInputUiState = this.cloneState(this.uiState);
    next.phase = VoiceInputPhase.TRANSCRIBING;
    next.audioLevel = 0;
    next.errorMessage = '';
    this.updateState(next);

    if (this.corePendingBytes.byteLength >= 640) {
      try {
        let offset: number = 0;
        while (this.corePendingBytes.byteLength - offset >= 1280) {
          eng.writeAudio(sid, this.corePendingBytes.subarray(offset, offset + 1280));
          offset += 1280;
        }
        if (this.corePendingBytes.byteLength - offset >= 640) {
          eng.writeAudio(sid, this.corePendingBytes.subarray(offset, offset + 640));
        }
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopSystemRecognizer.flushPending', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    this.corePendingBytes = new Uint8Array(0);

    try {
      eng.finish(sid);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'stopSystemRecognizer.finish', CohavoraLogger.formatSafeError(err as Object));
    }

    if (this.sessionGen !== gen || this.coreEngine !== eng || this.coreSessionId !== sid) return;
    this.clearStopTimeout();
    this.stopTimeoutTimerId = setTimeout(() => {
      this.stopTimeoutTimerId = -1;
      if (this.sessionGen !== gen) {
        return;
      }
      const leftover: string = this.uiState.partialText.trim();
      const target: VoiceInputTarget | '' = this.activeTarget;
      this.destroySystemRecognizer().catch((err: Object): void => {
        CohavoraLogger.warn(LOG_TAG, 'stopSystemRecognizer.timeoutDestroy', err);
      });
      if (leftover.length > 0 && target !== '') {
        this.commitResult(target, leftover);
      } else {
        this.resetToIdle();
      }
    }, SYSTEM_STOP_TIMEOUT_MS);
  }

  private async destroySystemRecognizer(): Promise<void> {
    this.clearStopTimeout();
    const eng: speechRecognizer.SpeechRecognitionEngine | null = this.coreEngine;
    const sid: string = this.coreSessionId;
    this.coreEngine = null;
    this.coreSessionId = '';
    this.corePendingBytes = new Uint8Array(0);
    if (eng !== null) {
      await SpeechEngine.enqueueCoreSpeechLifecycle(async (): Promise<void> => {
        try {
          if (sid.length > 0) {
            eng.cancel(sid);
          }
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'destroySystemRecognizer.cancel', CohavoraLogger.formatSafeError(err as Object));
        }
        try {
          eng.shutdown();
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'destroySystemRecognizer.shutdown', CohavoraLogger.formatSafeError(err as Object));
        }
        SpeechEngine.adjustCoreSpeechBusy(-1);
      });
    }
  }

  private async startCloudRecording(
    gen: number,
    target: VoiceInputTarget,
    endpoint: string,
    apiKey: string,
    plan: StreamingSpeechPlan,
    useMeetingMicTap: boolean,
    vadAutoSegment: boolean,
    usedCustomEndpoint: boolean
  ): Promise<void> {
    this.usingCloudBackend = true;
    this.activeEndpoint = endpoint;
    this.activeApiKey = apiKey;
    this.activeSpeechModel = plan.effectiveModel;
    this.activeUsedCustomEndpoint = usedCustomEndpoint;
    this.activeVadAutoSegment = !plan.isStreamingWs && vadAutoSegment;
    this.vadStopPending = false;
    this.vadCommittedAny = false;
    this.streamingCommittedAny = false;
    this.streamingFinishRequested = false;
    this.streamingHadPcm = false;
    this.queuedVadPcms = [];
    this.pcmChunks = [];
    this.pcmBufferedBytes = 0;
    this.totalCapturedBytes = 0;
    this.smoothedAudioLevel = 0;

    if (plan.isStreamingWs && plan.wsProtocol !== null) {
      const cfg: StreamingSpeechConfig = {
        protocol: plan.wsProtocol,
        endpointUrl: plan.resolvedUrl,
        apiKey: apiKey,
        model: plan.effectiveModel,
        language: VoiceSpeechSupport.normalizeSpeechLanguage(this.activeSpeechLanguage),
        prompt: this.activeSpeechPrompt,
        customHeaders: this.activeCustomHeaders,
        enableServerVad: vadAutoSegment,
        connectTimeoutMs: this.activeConnectTimeoutMs,
        idleTimeoutMs: this.activeIdleTimeoutMs,
        allowCleartextHttp: this.activeAllowCleartextHttp
      };
      const session: StreamingSpeechSession = new StreamingSpeechSession(cfg, {
        onResult: (result: StreamingSpeechResult): void => {
          if (this.sessionGen !== gen) {
            return;
          }
          const clean: string = VoiceSpeechSupport.sanitizeRecognizedText(result.text);
          if (clean.length === 0) {
            return;
          }
          if (result.isFinal) {
            this.streamingCommittedAny = true;
            this.commitSegmentKeepPhase(target, clean);
          } else {
            const next: VoiceInputUiState = this.cloneState(this.uiState);
            next.partialText = clean;
            this.updateState(next);
          }
        },
        onError: (safeError: string): void => {
          if (this.sessionGen !== gen) {
            return;
          }
          this.activeStreamingSession = null;
          this.clearMaxDurationTimer();
          this.stopCaptureSources().catch((err: Object): void => {
            CohavoraLogger.warn(LOG_TAG, 'streaming.onError.stopCapture', err);
          });
          this.setError(
            target,
            CoreMediaStrings.voiceTranscriptionFailed(safeError)
          );
        },
        onFinished: (): void => {
          if (this.sessionGen !== gen) {
            return;
          }
          this.activeStreamingSession = null;
          this.clearMaxDurationTimer();
          this.stopCaptureSources().catch((err: Object): void => {
            CohavoraLogger.warn(LOG_TAG, 'streaming.onFinished.stopCapture', err);
          });
          const leftover: string = this.uiState.partialText.trim();
          if (leftover.length > 0) {
            this.commitResult(target, leftover);
          } else if (this.streamingCommittedAny) {
            this.resetToIdle();
          } else if (!this.streamingHadPcm) {
            this.setError(
              target,
              CoreMediaStrings.voiceTooShort()
            );
          } else {
            this.setError(
              target,
              CoreMediaStrings.voiceNoSpeech()
            );
          }
        }
      });
      this.activeStreamingSession = session;
      session.start();
    } else {
      this.activeStreamingSession = null;
    }

    if (this.activeVadAutoSegment) {
      this.vadSegmenter = new DictationVadSegmenter({
        sampleRate: SAMPLE_RATE_HZ,
        thresholdDb: this.activeVadThresholdDb,
        preRollMs: 200,
        silenceCommitMs: this.activeVadSilenceCommitMs
      });
    } else {
      this.vadSegmenter = null;
    }

    if (useMeetingMicTap && this.bindMeetingPcmTap !== null) {
      this.recordingActive = true;
      this.activeTapAttached = true;
      try {
        this.bindMeetingPcmTap(this.onMeetingTapFrame);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'startCloudSession.bindTap', err as Object);
        this.activeTapAttached = false;
        this.recordingActive = false;
        if (this.activeStreamingSession !== null) {
          this.activeStreamingSession.abort();
          this.activeStreamingSession = null;
        }
        this.setError(target, AppStrings.get('copilot_voice_mic_busy_in_meeting'));
        return;
      }
    } else if (useMeetingMicTap) {
      if (this.activeStreamingSession !== null) {
        this.activeStreamingSession.abort();
        this.activeStreamingSession = null;
      }
      this.setError(target, AppStrings.get('copilot_voice_mic_busy_in_meeting'));
      return;
    } else {
      const capStarted: boolean = await this.startStandaloneAudioCapturer(gen);
      if (this.sessionGen !== gen) {
        return;
      }
      if (!capStarted) {
        if (this.activeStreamingSession !== null) {
          this.activeStreamingSession.abort();
          this.activeStreamingSession = null;
        }
        this.setError(
          target,
          CoreMediaStrings.voiceMicStartFailed()
        );
        return;
      }
    }

    this.armMaxDurationTimer(gen);
    const baseLabel: string = plan.isStreamingWs
      ? AppStrings.get('copilot_voice_backend_cloud_ws')
      : AppStrings.get('copilot_voice_backend_cloud_http');
    const backendLabel: string = useMeetingMicTap
      ? `${AppStrings.get('copilot_voice_backend_meeting_tap')} · ${plan.effectiveModel}`
      : `${baseLabel} · ${plan.effectiveModel}`;

    this.updateState({
      phase: VoiceInputPhase.LISTENING,
      target: target,
      partialText: '',
      audioLevel: 0,
      backendLabel: backendLabel,
      errorMessage: '',
      committedSeq: this.uiState.committedSeq,
      committedText: this.uiState.committedText,
      committedTarget: this.uiState.committedTarget
    });
  }

  private async startStandaloneAudioCapturer(gen: number): Promise<boolean> {
    const current = (): boolean => this.sessionGen === gen &&
      (this.usingCloudBackend || (!this.coreCaptureEnding && this.coreSessionId.length > 0));
    const streamInfo: audio.AudioStreamInfo = {
      samplingRate: audio.AudioSamplingRate.SAMPLE_RATE_16000,
      channels: audio.AudioChannel.CHANNEL_1,
      sampleFormat: audio.AudioSampleFormat.SAMPLE_FORMAT_S16LE,
      encodingType: audio.AudioEncodingType.ENCODING_TYPE_RAW
    };
    const sources: Array<audio.SourceType> = [
      audio.SourceType.SOURCE_TYPE_VOICE_RECOGNITION,
      audio.SourceType.SOURCE_TYPE_MIC
    ];
    for (let i: number = 0; i < sources.length; i++) {
      if (!current()) return false;
      let created: audio.AudioCapturer | null = null;
      try {
        created = await audio.createAudioCapturer({
          streamInfo: streamInfo,
          capturerInfo: {
            source: sources[i],
            capturerFlags: 0
          }
        });
        if (!current()) {
          try {
            await created.release();
          } catch (err) {
            CohavoraLogger.debug(LOG_TAG, 'startStandaloneCapturer.staleRelease', CohavoraLogger.formatSafeError(err as Object));
          }
          return false;
        }
        this.capturer = created;
        this.recordingActive = true;
        created.on('readData', this.onCapturerReadData);
        await created.start();
        return current() && this.capturer === created;
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'startStandaloneCapturer', err as Object);
        if (!current() || (created !== null && this.capturer !== created)) return false;
        this.recordingActive = false;
        this.capturer = null;
        if (created !== null) {
          try {
            await created.release();
          } catch (relErr) {
            CohavoraLogger.debug(LOG_TAG, 'startStandaloneCapturer.errRelease', CohavoraLogger.formatSafeError(relErr as Object));
          }
        }
      }
    }
    return false;
  }

  private async stopCaptureSources(): Promise<void> {
    if (this.captureRelease !== null) return this.captureRelease;
    const release = this.releaseCaptureSources();
    this.captureRelease = release;
    try {
      await release;
    } finally {
      if (this.captureRelease === release) this.captureRelease = null;
    }
  }

  private async releaseCaptureSources(): Promise<void> {
    this.recordingActive = false;
    if (this.activeTapAttached) {
      this.activeTapAttached = false;
      if (this.bindMeetingPcmTap !== null) {
        try {
          this.bindMeetingPcmTap(null);
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'stopCaptureSources.unbindTap', CohavoraLogger.formatSafeError(err as Object));
        }
      }
    }
    const cap: audio.AudioCapturer | null = this.capturer;
    this.capturer = null;
    if (cap !== null) {
      try {
        cap.off('readData', this.onCapturerReadData);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopCaptureSources.offReadData', CohavoraLogger.formatSafeError(err as Object));
      }
      try {
        await cap.stop();
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopCaptureSources.stop', CohavoraLogger.formatSafeError(err as Object));
      }
      try {
        await cap.release();
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopCaptureSources.release', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  private handleCapturedPcm16k(pcmBuffer: ArrayBuffer, expectedGen: number): void {
    if (!this.recordingActive || this.sessionGen !== expectedGen || pcmBuffer.byteLength < 2) {
      return;
    }
    let bytes: Uint8Array = new Uint8Array(pcmBuffer);
    const remainingCap: number = MAX_PCM_BYTES - this.totalCapturedBytes;
    if (remainingCap <= 0) {
      this.stop().catch((err: Object): void => {
        CohavoraLogger.warn(LOG_TAG, 'handlePcm.capZeroStop', err);
      });
      return;
    }
    let reachedCap: boolean = false;
    if (bytes.byteLength >= remainingCap) {
      const evenCap: number = remainingCap - (remainingCap % 2);
      if (evenCap <= 0) {
        this.stop().catch((err: Object): void => {
          CohavoraLogger.warn(LOG_TAG, 'handlePcm.evenCapZeroStop', err);
        });
        return;
      }
      bytes = bytes.subarray(0, evenCap);
      reachedCap = true;
    }
    this.totalCapturedBytes += bytes.byteLength;

    if (!this.usingCloudBackend) {
      const rawLevel: number = computePcm16LeNormalizedLevel(bytes);
      this.smoothedAudioLevel = this.smoothedAudioLevel * 0.45 + rawLevel * 0.55;
      this.updateListeningAudioLevel(this.smoothedAudioLevel);
      this.writeBytesToCoreSpeechKit(bytes);
      if (reachedCap) {
        this.stop().catch((err: Object): void => {
          CohavoraLogger.warn(LOG_TAG, 'handlePcm.coreReachedCapStop', err);
        });
      }
      return;
    }

    if (this.activeStreamingSession !== null) {
      this.streamingHadPcm = true;
      const rawLevel: number = computePcm16LeNormalizedLevel(bytes);
      this.smoothedAudioLevel = this.smoothedAudioLevel * 0.45 + rawLevel * 0.55;
      this.updateListeningAudioLevel(this.smoothedAudioLevel);
      this.activeStreamingSession.pushPcm16Bytes(bytes, SAMPLE_RATE_HZ);
      if (reachedCap) {
        this.stop().catch((err: Object): void => {
          CohavoraLogger.warn(LOG_TAG, 'handlePcm.streamReachedCapStop', err);
        });
      }
      return;
    }

    if (this.activeVadAutoSegment && this.vadSegmenter !== null) {
      const outcome: DictationVadOutcome = this.vadSegmenter.pushPcm16Bytes(bytes);
      this.smoothedAudioLevel = this.smoothedAudioLevel * 0.45 + outcome.audioLevel * 0.55;
      this.updateListeningAudioLevel(this.smoothedAudioLevel);
      const completed: Array<Uint8Array> | undefined = outcome.completedSegments;
      if (completed !== undefined && completed.length > 0) {
        for (let i: number = 0; i < completed.length; i++) {
          this.enqueueVadPcm(expectedGen, completed[i]);
        }
      }
      if (reachedCap) {
        this.stop().catch((err: Object): void => {
          CohavoraLogger.warn(LOG_TAG, 'handlePcm.vadReachedCapStop', err);
        });
      }
      return;
    }

    const rawLevel: number = computePcm16LeNormalizedLevel(bytes);
    this.smoothedAudioLevel = this.smoothedAudioLevel * 0.45 + rawLevel * 0.55;
    this.updateListeningAudioLevel(this.smoothedAudioLevel);
    const copy: Uint8Array = new Uint8Array(bytes.byteLength);
    copy.set(bytes);
    this.pcmChunks.push(copy);
    this.pcmBufferedBytes += copy.byteLength;

    if (reachedCap) {
      this.stop().catch((err: Object): void => {
        CohavoraLogger.warn(LOG_TAG, 'handlePcm.httpReachedCapStop', err);
      });
    }
  }

  private writeBytesToCoreSpeechKit(bytes: Uint8Array): void {
    const eng: speechRecognizer.SpeechRecognitionEngine | null = this.coreEngine;
    const sid: string = this.coreSessionId;
    if (eng === null || sid.length === 0) {
      return;
    }
    let combined: Uint8Array;
    if (this.corePendingBytes.byteLength > 0) {
      combined = new Uint8Array(this.corePendingBytes.byteLength + bytes.byteLength);
      combined.set(this.corePendingBytes, 0);
      combined.set(bytes, this.corePendingBytes.byteLength);
    } else {
      combined = bytes;
    }
    let offset: number = 0;
    while (offset + 1280 <= combined.byteLength) {
      try {
        eng.writeAudio(sid, combined.subarray(offset, offset + 1280));
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'writeBytesToCoreSpeechKit', err as Object);
        this.corePendingBytes = new Uint8Array(0);
        return;
      }
      offset += 1280;
    }
    this.corePendingBytes = offset < combined.byteLength
      ? combined.slice(offset)
      : new Uint8Array(0);
  }

  private enqueueVadPcm(gen: number, pcmBytes: Uint8Array): void {
    if (pcmBytes.byteLength === 0 || this.sessionGen !== gen) {
      return;
    }
    if (this.queuedVadPcms.length >= MAX_QUEUED_VAD_SEGMENTS) {
      this.queuedVadPcms.shift();
    }
    this.queuedVadPcms.push(pcmBytes);
    this.pumpVadUploads(gen).catch((err: Object): void => {
      CohavoraLogger.warn(LOG_TAG, 'enqueueVadPcm.pumpVadUploads', err);
    });
  }

  private async pumpVadUploads(gen: number): Promise<void> {
    if (this.vadUploading || this.sessionGen !== gen) {
      return;
    }
    if (this.queuedVadPcms.length === 0) {
      if (this.vadStopPending && !this.recordingActive) {
        this.finalizeVadStopState();
      }
      return;
    }
    this.vadUploading = true;
    try {
      while (this.queuedVadPcms.length > 0 && this.sessionGen === gen) {
        const nextPcm: Uint8Array | undefined = this.queuedVadPcms.shift();
        if (nextPcm === undefined || nextPcm.byteLength < 44) {
          continue;
        }
        const wavBytes: Uint8Array = SpeechProbeAudio.encodePcm16BytesToWavBytes(nextPcm, SAMPLE_RATE_HZ);
        const res: SpeechTranscriptionResult = await this.executeHttpTranscription(wavBytes);
        if (this.sessionGen !== gen) {
          return;
        }
        if (!res.ok) {
          await this.stopCaptureSources();
          this.queuedVadPcms = [];
          this.vadStopPending = false;
          const target: VoiceInputTarget | '' = this.activeTarget;
          if (target !== '') {
            this.setError(target, res.errorMessage);
          } else {
            this.resetToIdle();
          }
          return;
        }
        const clean: string = VoiceSpeechSupport.sanitizeRecognizedText(res.text);
        if (clean.length > 0 && this.activeTarget !== '') {
          this.vadCommittedAny = true;
          if (this.vadStopPending && this.queuedVadPcms.length === 0 && !this.recordingActive) {
            this.vadStopPending = false;
            this.commitResult(this.activeTarget, clean);
            return;
          }
          this.commitSegmentKeepPhase(this.activeTarget, clean);
        }
      }
      if (this.sessionGen === gen && this.vadStopPending && !this.recordingActive && this.queuedVadPcms.length === 0) {
        this.finalizeVadStopState();
      }
    } finally {
      this.vadUploading = false;
      this.activeHttpReq = null;
    }
  }

  private finalizeVadStopState(): void {
    this.vadStopPending = false;
    if (this.vadCommittedAny) {
      this.resetToIdle();
    } else if (this.activeTarget !== '') {
      this.setError(
        this.activeTarget,
        CoreMediaStrings.voiceNoSpeech()
      );
    } else {
      this.resetToIdle();
    }
  }

  private async finishCloudRecording(gen: number): Promise<void> {
    if (this.sessionGen !== gen) {
      return;
    }
    const streamSession: StreamingSpeechSession | null = this.activeStreamingSession;
    if (streamSession !== null) {
      this.streamingFinishRequested = true;
      const next: VoiceInputUiState = this.cloneState(this.uiState);
      next.phase = VoiceInputPhase.TRANSCRIBING;
      next.audioLevel = 0;
      next.errorMessage = '';
      this.updateState(next);
      streamSession.finish();
      return;
    }

    if (this.activeVadAutoSegment) {
      this.vadStopPending = true;
      if (this.vadSegmenter !== null) {
        const tailPcm: Uint8Array | null = this.vadSegmenter.flushPendingPcm();
        if (tailPcm !== null && tailPcm.byteLength >= 3200) {
          if (this.queuedVadPcms.length >= MAX_QUEUED_VAD_SEGMENTS) {
            this.queuedVadPcms.shift();
          }
          this.queuedVadPcms.push(tailPcm);
        }
      }
      if (this.vadUploading || this.queuedVadPcms.length > 0) {
        const next: VoiceInputUiState = this.cloneState(this.uiState);
        next.phase = VoiceInputPhase.TRANSCRIBING;
        next.audioLevel = 0;
        next.errorMessage = '';
        this.updateState(next);
        await this.pumpVadUploads(gen);
      } else if (this.vadCommittedAny) {
        this.vadStopPending = false;
        this.resetToIdle();
      } else if (this.activeTarget !== '') {
        this.vadStopPending = false;
        this.setError(
          this.activeTarget,
          CoreMediaStrings.voiceTooShort()
        );
      } else {
        this.vadStopPending = false;
        this.resetToIdle();
      }
      return;
    }

    const totalBytes: number = this.pcmBufferedBytes;
    const chunks: Array<Uint8Array> = this.pcmChunks;
    this.pcmChunks = [];
    this.pcmBufferedBytes = 0;

    if (totalBytes < MIN_SPEECH_BYTES) {
      if (this.activeTarget !== '') {
        this.setError(
          this.activeTarget,
          CoreMediaStrings.voiceTooShort()
        );
      } else {
        this.resetToIdle();
      }
      return;
    }

    const next: VoiceInputUiState = this.cloneState(this.uiState);
    next.phase = VoiceInputPhase.TRANSCRIBING;
    next.audioLevel = 0;
    next.errorMessage = '';
    this.updateState(next);

    const mergedPcm: Uint8Array = new Uint8Array(totalBytes);
    let offset: number = 0;
    for (let i: number = 0; i < chunks.length; i++) {
      mergedPcm.set(chunks[i], offset);
      offset += chunks[i].byteLength;
    }
    const wavBytes: Uint8Array = SpeechProbeAudio.encodePcm16BytesToWavBytes(mergedPcm, SAMPLE_RATE_HZ);
    const res: SpeechTranscriptionResult = await this.executeHttpTranscription(wavBytes);
    this.activeHttpReq = null;
    if (this.sessionGen !== gen) {
      return;
    }

    if (!res.ok) {
      if (this.activeTarget !== '') {
        this.setError(this.activeTarget, res.errorMessage);
      } else {
        this.resetToIdle();
      }
      return;
    }

    const clean: string = VoiceSpeechSupport.sanitizeRecognizedText(res.text);
    if (clean.length === 0) {
      if (this.activeTarget !== '') {
        this.setError(
          this.activeTarget,
          CoreMediaStrings.voiceNoSpeech()
        );
      } else {
        this.resetToIdle();
      }
      return;
    }

    if (this.activeTarget !== '') {
      this.commitResult(this.activeTarget, clean);
    } else {
      this.resetToIdle();
    }
  }

  private async executeHttpTranscription(wavBytes: Uint8Array): Promise<SpeechTranscriptionResult> {
    const langForApi: string = this.activeSpeechLanguage.toLowerCase() !== 'auto'
      ? this.activeSpeechLanguage
      : this.activeLanguageTag;
    return VoiceSpeechSupport.transcribeAudioMultiProtocol({
      endpoint: this.activeEndpoint,
      apiKey: this.activeApiKey,
      model: this.activeSpeechModel,
      languageTag: langForApi,
      prompt: this.activeSpeechPrompt,
      customHeaders: this.activeCustomHeaders,
      wavBytes: wavBytes,
      usedCustomEndpoint: this.activeUsedCustomEndpoint,
      allowCleartextHttp: this.activeAllowCleartextHttp,
      connectTimeoutMs: this.activeConnectTimeoutMs,
      idleTimeoutMs: this.activeIdleTimeoutMs,
      onHandle: (req: http.HttpRequest | null) => {
        this.activeHttpReq = req;
      }
    });
  }

  private async cancelInternal(clearError: boolean): Promise<void> {
    this.sessionGen += 1;
    this.clearMaxDurationTimer();
    this.clearStopTimeout();

    await this.stopCaptureSources();
    await this.destroySystemRecognizer();

    if (this.activeStreamingSession !== null) {
      this.activeStreamingSession.abort();
      this.activeStreamingSession = null;
    }
    if (this.activeHttpReq !== null) {
      try {
        this.activeHttpReq.destroy();
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'cancelInternal.destroyHttpReq', CohavoraLogger.formatSafeError(err as Object));
      }
      this.activeHttpReq = null;
    }

    this.streamingCommittedAny = false;
    this.streamingFinishRequested = false;
    this.streamingHadPcm = false;
    this.queuedVadPcms = [];
    this.vadUploading = false;
    this.vadStopPending = false;
    this.vadCommittedAny = false;
    this.pcmChunks = [];
    this.pcmBufferedBytes = 0;
    this.totalCapturedBytes = 0;
    this.smoothedAudioLevel = 0;
    if (this.vadSegmenter !== null) {
      this.vadSegmenter.reset();
      this.vadSegmenter = null;
    }

    const next: VoiceInputUiState = this.cloneState(this.uiState);
    next.phase = VoiceInputPhase.IDLE;
    next.partialText = '';
    next.audioLevel = 0;
    next.backendLabel = '';
    if (clearError) {
      next.errorMessage = '';
    }
    this.updateState(next);
  }

  private armMaxDurationTimer(gen: number): void {
    this.clearMaxDurationTimer();
    this.maxDurationTimerId = setTimeout(() => {
      this.maxDurationTimerId = -1;
      if (this.sessionGen === gen && this.uiState.phase === VoiceInputPhase.LISTENING) {
        this.stop().catch((err: Object): void => {
          CohavoraLogger.warn(LOG_TAG, 'maxDuration.stop', err);
        });
      }
    }, MAX_DICTATION_DURATION_MS);
  }

  private clearMaxDurationTimer(): void {
    if (this.maxDurationTimerId >= 0) {
      clearTimeout(this.maxDurationTimerId);
      this.maxDurationTimerId = -1;
    }
  }

  private clearStopTimeout(): void {
    if (this.stopTimeoutTimerId >= 0) {
      clearTimeout(this.stopTimeoutTimerId);
      this.stopTimeoutTimerId = -1;
    }
  }

  private updateListeningAudioLevel(level: number): void {
    if (this.uiState.phase !== VoiceInputPhase.LISTENING) {
      return;
    }
    const next: VoiceInputUiState = this.cloneState(this.uiState);
    next.audioLevel = level;
    this.updateState(next);
  }

  private resetToIdle(): void {
    const next: VoiceInputUiState = this.cloneState(this.uiState);
    next.phase = VoiceInputPhase.IDLE;
    next.partialText = '';
    next.audioLevel = 0;
    next.backendLabel = '';
    this.updateState(next);
  }

  private commitSegmentKeepPhase(target: VoiceInputTarget, text: string): void {
    const next: VoiceInputUiState = this.cloneState(this.uiState);
    next.target = target;
    next.partialText = '';
    next.errorMessage = '';
    next.committedSeq = this.uiState.committedSeq + 1;
    next.committedText = text.slice(0, 2000);
    next.committedTarget = target;
    this.updateState(next);
  }

  private commitResult(target: VoiceInputTarget, text: string): void {
    const next: VoiceInputUiState = this.cloneState(this.uiState);
    next.phase = VoiceInputPhase.IDLE;
    next.target = target;
    next.partialText = '';
    next.audioLevel = 0;
    next.backendLabel = '';
    next.errorMessage = '';
    next.committedSeq = this.uiState.committedSeq + 1;
    next.committedText = text.slice(0, 2000);
    next.committedTarget = target;
    this.updateState(next);
  }

  private setError(target: VoiceInputTarget, message: string): void {
    const next: VoiceInputUiState = this.cloneState(this.uiState);
    next.phase = VoiceInputPhase.IDLE;
    next.target = target;
    next.partialText = '';
    next.audioLevel = 0;
    next.backendLabel = '';
    next.errorMessage = message;
    this.updateState(next);
  }

  private cloneState(src: VoiceInputUiState): VoiceInputUiState {
    return {
      phase: src.phase,
      target: src.target,
      partialText: src.partialText,
      audioLevel: src.audioLevel,
      backendLabel: src.backendLabel,
      errorMessage: src.errorMessage,
      committedSeq: src.committedSeq,
      committedText: src.committedText,
      committedTarget: src.committedTarget
    };
  }

  private updateState(next: VoiceInputUiState): void {
    this.uiState = next;
    const snapshot: VoiceInputUiState = this.cloneState(next);
    const listSnapshot: Array<VoiceInputStateListener> = this.listeners.slice();
    for (let i: number = 0; i < listSnapshot.length; i++) {
      try {
        listSnapshot[i](snapshot);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'updateState.listener', err as Object);
      }
    }
  }
}
