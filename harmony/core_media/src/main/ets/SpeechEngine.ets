// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { speechRecognizer } from '@kit.CoreSpeechKit';
import { audio } from '@kit.AudioKit';
import { http } from '@kit.NetworkKit';
import { taskpool, util } from '@kit.ArkTS';
import { CohavoraLogger } from 'core_kernel';
import { AppStrings } from 'core_model';
import { SafeLogRedactor } from 'core_network';
import { AiModelCapabilitiesResolver } from './AiModelCapabilities';
import { CoreMediaStrings } from './CoreMediaStrings';
import {
  SpeechTranscriptionResult,
  StreamingSpeechCallbacks,
  StreamingSpeechConfig,
  StreamingSpeechPlan,
  StreamingSpeechPlanner,
  StreamingSpeechResult,
  StreamingSpeechSession,
  VoiceSpeechSupport
} from './StreamingSpeechClient';
import { buildWavFileTask } from './SpeechWavWorker';

const SPEECH_LOG_TAG: string = 'SpeechEngine';

export enum SpeechEngineBackend {
  IDLE = 'idle',
  CORE_SPEECH_KIT = 'core_speech_kit',
  STREAMING_WS = 'streaming_ws',
  WHISPER_HTTP_STREAM = 'whisper_http_stream'
}

export interface SpeechTranscriptEvent {
  text: string;
  isFinal: boolean;
  language: string;
  backend: SpeechEngineBackend;
}

export interface DictationVadConfig {
  sampleRate?: number;
  thresholdDb?: number;
  preRollMs?: number;
  silenceCommitMs?: number;
  minSpeechMs?: number;
  maxUtteranceMs?: number;
}

export interface DictationVadOutcome {
  audioLevel: number;
  isSpeaking: boolean;
  completedPcm: Uint8Array | null;
  completedSegments?: Array<Uint8Array>;
}

export interface SpeechWhisperFallbackOptions {
  model?: string;
  language?: string;
  prompt?: string;
  customHeaders?: Record<string, string>;
  vadEnabled?: boolean;
  vadThresholdDb?: number;
  vadSilenceCommitMs?: number;
  connectTimeoutMs?: number;
  idleTimeoutMs?: number;
  usedCustomEndpoint?: boolean;
  allowCleartextHttp?: boolean;
}

export interface SpeechWhisperConfig {
  endpointUrl: string;
  apiKey: string;
  model?: string;
  language?: string;
  prompt?: string;
  customHeaders?: Record<string, string>;
  vadEnabled?: boolean;
  vadThresholdDb?: number;
  vadSilenceCommitMs?: number;
  connectTimeoutMs?: number;
  idleTimeoutMs?: number;
  usedCustomEndpoint?: boolean;
  allowCleartextHttp?: boolean;
}

export type SpeechTranscriptCallback = (event: SpeechTranscriptEvent) => void;
export type SpeechStatusCallback = (backend: SpeechEngineBackend, statusText: string) => void;
export type SpeechAudioLevelCallback = (audioLevel: number, isSpeaking: boolean) => void;

const SAMPLE_RATE_HZ: number = 16000;
const CHANNELS: number = 1;
const WHISPER_FLUSH_BYTES: number = 16000 * 2 * 3; // ~3 seconds of 16kHz mono PCM16
const MAX_PENDING_VAD_SEGMENTS: number = 8;
const CORE_SPEECH_ROTATE_BYTES: number = 1760000; // 55s * 16kHz * 2B
const CORE_SPEECH_ROTATE_MS: number = 55000;
const CORE_SPEECH_ERR_MAX_LENGTH: number = 1002200003;

/**
 * Pure algorithmic Voice Activity Detection segmenter for 16kHz mono PCM16 streams:
 * computes 50ms-subframe RMS energy in dBFS, preserves a pre-roll ring buffer (default 200ms),
 * and commits complete utterances only on trailing silence (or max-utterance cap) so words
 * are never chopped mid-syllable.
 */
export class DictationVadSegmenter {
  public readonly sampleRate: number;
  public readonly thresholdDb: number;
  public readonly preRollMs: number;
  public readonly silenceCommitMs: number;
  public readonly minSpeechMs: number;
  public readonly maxUtteranceMs: number;

  private readonly preRollMaxSamples: number;
  private readonly preRollRing: Int16Array;
  private preRollWriteIdx: number = 0;
  private preRollFilled: number = 0;

  private readonly silenceCommitSamples: number;
  private readonly minSpeechSamples: number;
  private readonly maxUtteranceSamples: number;
  private readonly frameStepSamples: number;

  private utteranceBuffer: Int16Array;
  private utteranceCount: number = 0;
  private speechSamplesCount: number = 0;
  private trailingSilenceSamples: number = 0;
  private inSpeech: boolean = false;
  private lastLevel: number = 0;
  private hasOddByte: boolean = false;
  private oddByteValue: number = 0;

  constructor(config?: DictationVadConfig) {
    const rawRate: number = config?.sampleRate ?? SAMPLE_RATE_HZ;
    this.sampleRate = Math.max(8000, Math.min(48000, Math.floor(rawRate)));
    this.thresholdDb = config?.thresholdDb !== undefined ? config.thresholdDb : -42;
    this.preRollMs = Math.max(0, Math.floor(config?.preRollMs ?? 200));
    this.silenceCommitMs = Math.max(100, Math.floor(config?.silenceCommitMs ?? 600));
    this.minSpeechMs = Math.max(50, Math.floor(config?.minSpeechMs ?? 220));
    this.maxUtteranceMs = Math.max(this.minSpeechMs, Math.floor(config?.maxUtteranceMs ?? 15000));

    this.preRollMaxSamples = Math.max(0, Math.floor((this.preRollMs * this.sampleRate) / 1000));
    this.preRollRing = new Int16Array(this.preRollMaxSamples);
    this.silenceCommitSamples = Math.max(1, Math.floor((this.silenceCommitMs * this.sampleRate) / 1000));
    this.minSpeechSamples = Math.max(1, Math.floor((this.minSpeechMs * this.sampleRate) / 1000));
    this.maxUtteranceSamples = Math.max(
      this.minSpeechSamples,
      Math.floor((this.maxUtteranceMs * this.sampleRate) / 1000)
    );
    this.frameStepSamples = Math.max(160, Math.floor(this.sampleRate / 20)); // 50ms slices
    this.utteranceBuffer = new Int16Array(Math.min(this.maxUtteranceSamples, this.sampleRate * 4));
  }

  public pushPcm16Bytes(bytes: Uint8Array): DictationVadOutcome {
    if (bytes.byteLength === 0) {
      return {
        audioLevel: this.lastLevel,
        isSpeaking: this.inSpeech,
        completedPcm: null,
        completedSegments: []
      };
    }

    let sourceOffset: number = 0;
    const totalAvailable: number = (this.hasOddByte ? 1 : 0) + bytes.byteLength;
    const sampleCount: number = Math.floor(totalAvailable / 2);
    if (sampleCount === 0) {
      this.hasOddByte = true;
      this.oddByteValue = bytes[0];
      return {
        audioLevel: this.lastLevel,
        isSpeaking: this.inSpeech,
        completedPcm: null,
        completedSegments: []
      };
    }

    const samples: Int16Array = new Int16Array(sampleCount);
    let outIdx: number = 0;
    if (this.hasOddByte) {
      const low: number = this.oddByteValue;
      const high: number = bytes[0];
      let val: number = low | (high << 8);
      if ((val & 0x8000) !== 0) {
        val -= 0x10000;
      }
      samples[outIdx++] = val;
      sourceOffset = 1;
      this.hasOddByte = false;
      this.oddByteValue = 0;
    }

    while (sourceOffset + 1 < bytes.byteLength) {
      const low: number = bytes[sourceOffset];
      const high: number = bytes[sourceOffset + 1];
      let val: number = low | (high << 8);
      if ((val & 0x8000) !== 0) {
        val -= 0x10000;
      }
      samples[outIdx++] = val;
      sourceOffset += 2;
    }

    if (sourceOffset < bytes.byteLength) {
      this.hasOddByte = true;
      this.oddByteValue = bytes[sourceOffset];
    }

    return this.pushPcm16(samples, outIdx);
  }

  public pushPcm16(samples: Int16Array, count: number = samples.length): DictationVadOutcome {
    const total: number = Math.min(count, samples.length);
    if (total <= 0) {
      return {
        audioLevel: this.lastLevel,
        isSpeaking: this.inSpeech,
        completedPcm: null,
        completedSegments: []
      };
    }
    const completedSegments: Array<Uint8Array> = [];
    let offset: number = 0;
    while (offset < total) {
      const end: number = Math.min(offset + this.frameStepSamples, total);
      const pcm: Uint8Array | null = this.processSubFrame(samples, offset, end);
      if (pcm !== null) {
        completedSegments.push(pcm);
      }
      offset = end;
    }
    const latest: Uint8Array | null = completedSegments.length > 0
      ? completedSegments[completedSegments.length - 1]
      : null;
    return {
      audioLevel: this.lastLevel,
      isSpeaking: this.inSpeech,
      completedPcm: latest,
      completedSegments: completedSegments
    };
  }

  public flushPendingPcm(): Uint8Array | null {
    const pcm: Uint8Array | null = (this.inSpeech && this.speechSamplesCount >= this.minSpeechSamples && this.utteranceCount > 0)
      ? DictationVadSegmenter.encodePcm16ToBytes(this.utteranceBuffer, this.utteranceCount)
      : null;
    this.reset();
    return pcm;
  }

  public reset(): void {
    this.inSpeech = false;
    this.utteranceCount = 0;
    this.speechSamplesCount = 0;
    this.trailingSilenceSamples = 0;
    this.preRollWriteIdx = 0;
    this.preRollFilled = 0;
    this.lastLevel = 0;
    this.hasOddByte = false;
    this.oddByteValue = 0;
  }

  public static encodePcm16ToBytes(samples: Int16Array, count: number): Uint8Array {
    const totalSamples: number = Math.max(0, Math.min(count, samples.length));
    const bytes: Uint8Array = new Uint8Array(totalSamples * 2);
    for (let i: number = 0; i < totalSamples; i++) {
      const s: number = samples[i];
      bytes[i * 2] = s & 0xff;
      bytes[i * 2 + 1] = (s >> 8) & 0xff;
    }
    return bytes;
  }

  private processSubFrame(samples: Int16Array, start: number, end: number): Uint8Array | null {
    const len: number = end - start;
    if (len <= 0) {
      return null;
    }
    let sumSq: number = 0;
    for (let i: number = start; i < end; i++) {
      const norm: number = samples[i] / 32768.0;
      sumSq += norm * norm;
    }
    const rms: number = Math.sqrt(sumSq / len);
    const db: number = rms <= 1e-9 ? -120.0 : 20.0 * Math.log10(rms);
    const hasSpeech: boolean = db >= this.thresholdDb;
    const rawLevel: number = rms * 3.5;
    this.lastLevel = Math.max(0, Math.min(1, rawLevel));

    if (!this.inSpeech) {
      if (hasSpeech) {
        this.inSpeech = true;
        this.speechSamplesCount = len;
        this.trailingSilenceSamples = 0;
        this.drainPreRollIntoUtterance();
        this.appendToUtterance(samples, start, len);
        if (this.utteranceCount >= this.maxUtteranceSamples) {
          return this.finalizeUtteranceIfEligible();
        }
      } else {
        this.appendToPreRoll(samples, start, len);
      }
      return null;
    }

    const accepted: number = this.appendToUtterance(samples, start, len);
    if (hasSpeech) {
      this.speechSamplesCount += accepted;
      this.trailingSilenceSamples = 0;
    } else {
      this.trailingSilenceSamples += accepted;
    }

    if (this.utteranceCount >= this.maxUtteranceSamples) {
      const pcm: Uint8Array | null = this.finalizeUtteranceIfEligible();
      const leftover: number = len - accepted;
      if (leftover > 0) {
        const remStart: number = start + accepted;
        if (hasSpeech) {
          this.inSpeech = true;
          this.speechSamplesCount = leftover;
          this.trailingSilenceSamples = 0;
          this.appendToUtterance(samples, remStart, leftover);
        } else {
          this.appendToPreRoll(samples, remStart, leftover);
        }
      }
      return pcm;
    }

    if (this.trailingSilenceSamples >= this.silenceCommitSamples) {
      return this.finalizeUtteranceIfEligible();
    }
    return null;
  }

  private finalizeUtteranceIfEligible(): Uint8Array | null {
    const pcm: Uint8Array | null = (this.speechSamplesCount >= this.minSpeechSamples && this.utteranceCount > 0)
      ? DictationVadSegmenter.encodePcm16ToBytes(this.utteranceBuffer, this.utteranceCount)
      : null;
    this.inSpeech = false;
    this.utteranceCount = 0;
    this.speechSamplesCount = 0;
    this.trailingSilenceSamples = 0;
    this.preRollWriteIdx = 0;
    this.preRollFilled = 0;
    return pcm;
  }

  private appendToPreRoll(samples: Int16Array, start: number, len: number): void {
    if (this.preRollMaxSamples <= 0 || len <= 0) {
      return;
    }
    if (len >= this.preRollMaxSamples) {
      const copyStart: number = start + (len - this.preRollMaxSamples);
      for (let i: number = 0; i < this.preRollMaxSamples; i++) {
        this.preRollRing[i] = samples[copyStart + i];
      }
      this.preRollWriteIdx = 0;
      this.preRollFilled = this.preRollMaxSamples;
      return;
    }
    for (let i: number = 0; i < len; i++) {
      this.preRollRing[this.preRollWriteIdx] = samples[start + i];
      this.preRollWriteIdx = (this.preRollWriteIdx + 1) % this.preRollMaxSamples;
      if (this.preRollFilled < this.preRollMaxSamples) {
        this.preRollFilled += 1;
      }
    }
  }

  private drainPreRollIntoUtterance(): void {
    if (this.preRollFilled <= 0 || this.preRollMaxSamples <= 0) {
      return;
    }
    const startIdx: number = (this.preRollWriteIdx - this.preRollFilled + this.preRollMaxSamples) % this.preRollMaxSamples;
    const ordered: Int16Array = new Int16Array(this.preRollFilled);
    for (let i: number = 0; i < this.preRollFilled; i++) {
      ordered[i] = this.preRollRing[(startIdx + i) % this.preRollMaxSamples];
    }
    this.appendToUtterance(ordered, 0, ordered.length);
    this.preRollWriteIdx = 0;
    this.preRollFilled = 0;
  }

  private appendToUtterance(samples: Int16Array, start: number, len: number): number {
    if (len <= 0 || this.utteranceCount >= this.maxUtteranceSamples) {
      return 0;
    }
    const toCopy: number = Math.min(len, this.maxUtteranceSamples - this.utteranceCount);
    this.ensureUtteranceCapacity(this.utteranceCount + toCopy);
    for (let i: number = 0; i < toCopy; i++) {
      this.utteranceBuffer[this.utteranceCount + i] = samples[start + i];
    }
    this.utteranceCount += toCopy;
    return toCopy;
  }

  private ensureUtteranceCapacity(needed: number): void {
    if (needed <= this.utteranceBuffer.length) {
      return;
    }
    const nextCap: number = Math.min(
      this.maxUtteranceSamples,
      Math.max(needed, this.utteranceBuffer.length * 2)
    );
    const grown: Int16Array = new Int16Array(nextCap);
    for (let i: number = 0; i < this.utteranceCount; i++) {
      grown[i] = this.utteranceBuffer[i];
    }
    this.utteranceBuffer = grown;
  }
}

/**
 * Plan A speech-to-text engine:
 * - Primary: HarmonyOS @kit.CoreSpeechKit offline/online streaming ASR (640/1280 byte 16kHz PCM16 frames)
 * - Fallback: VAD-segmented WAV-chunked OpenAI/Whisper-compatible HTTP transcription (supports HTTPS & loopback HTTP)
 */
export class SpeechEngine {
  private static lifecycleChain: Promise<void> = Promise.resolve();
  private static coreSpeechBusyCount: number = 0;

  public static enqueueCoreSpeechLifecycle<T>(op: () => Promise<T>): Promise<T> {
    const runPromise: Promise<T> = SpeechEngine.lifecycleChain.then(op, op);
    SpeechEngine.lifecycleChain = runPromise.then((): void => {}, (): void => {});
    return runPromise;
  }

  public static isCoreSpeechBusy(): boolean {
    return SpeechEngine.coreSpeechBusyCount > 0;
  }

  public static adjustCoreSpeechBusy(delta: number): void {
    SpeechEngine.coreSpeechBusyCount = Math.max(0, SpeechEngine.coreSpeechBusyCount + delta);
  }

  private static enqueueLifecycle<T>(op: () => Promise<T>): Promise<T> {
    return SpeechEngine.enqueueCoreSpeechLifecycle(op);
  }

  private engine: speechRecognizer.SpeechRecognitionEngine | null = null;
  private capturer: audio.AudioCapturer | null = null;
  private activeSessionId: string = '';
  private readonly allowCloud: () => boolean;
  private readonly useExternalPcmSource: boolean;

  constructor(allowCloud: () => boolean, useExternalPcmSource: boolean = false) {
    this.allowCloud = allowCloud;
    this.useExternalPcmSource = useExternalPcmSource;
  }

  private running: boolean = false;
  private backend: SpeechEngineBackend = SpeechEngineBackend.IDLE;
  private languageTag: string = 'zh-CN';
  private whisperUrl: string = '';
  private whisperApiKey: string = '';
  private whisperModel: string = 'whisper-1';
  private whisperLanguage: string = 'auto';
  private whisperPrompt: string = '';
  private whisperCustomHeaders: Record<string, string> = {};
  private whisperConnectTimeoutMs: number = 8000;
  private whisperIdleTimeoutMs: number = 20000;
  private whisperUsedCustomEndpoint: boolean = false;
  private whisperAllowCleartextHttp: boolean = false;
  private vadEnabled: boolean = true;
  private vadThresholdDb: number = -42;
  private vadSilenceCommitMs: number = 600;
  private vadSegmenter: DictationVadSegmenter = new DictationVadSegmenter();
  private pendingVadSegments: Array<Uint8Array> = [];
  private pcmChunks: Array<Uint8Array> = [];
  private pcmBufferedBytes: number = 0;
  private whisperUploading: boolean = false;
  private whisperPumpPromise: Promise<void> | null = null;
  private activeWhisperReq: http.HttpRequest | null = null;
  private streamingSession: StreamingSpeechSession | null = null;
  private streamingFallbackUrl: string = '';
  private coreSpeechPendingBytes: Uint8Array = new Uint8Array(0);
  private sessionAudioBytes: number = 0;
  private sessionStartedAtMs: number = 0;

  private readonly onCapturerReadData = (buf: ArrayBuffer): void => {
    this.pushPcm16Frame(buf);
  };

  private transcriptCallback: SpeechTranscriptCallback | null = null;
  private statusCallback: SpeechStatusCallback | null = null;
  private audioLevelCallback: SpeechAudioLevelCallback | null = null;

  public setCallbacks(
    onTranscript: SpeechTranscriptCallback | null,
    onStatus: SpeechStatusCallback | null = null
  ): void {
    this.transcriptCallback = onTranscript;
    this.statusCallback = onStatus;
  }

  public setAudioLevelCallback(onAudioLevel: SpeechAudioLevelCallback | null): void {
    this.audioLevelCallback = onAudioLevel;
  }

  public configureWhisperFallback(
    endpointUrl: string,
    apiKey: string,
    options?: SpeechWhisperFallbackOptions
  ): void {
    this.whisperUrl = endpointUrl.trim();
    this.whisperApiKey = apiKey.trim();
    if (options !== undefined) {
      if (options.model !== undefined) {
        const cleanModel: string = options.model.trim();
        this.whisperModel = cleanModel.length > 0 ? cleanModel : 'whisper-1';
      }
      if (options.language !== undefined) {
        const cleanLang: string = options.language.trim();
        this.whisperLanguage = cleanLang.length > 0 ? cleanLang : 'auto';
      }
      if (options.prompt !== undefined) {
        this.whisperPrompt = options.prompt.trim().slice(0, 1000);
      }
      if (options.customHeaders !== undefined) {
        this.whisperCustomHeaders = AiModelCapabilitiesResolver.validateAndSanitizeCustomHeaders(
          options.customHeaders
        );
      }
      if (options.connectTimeoutMs !== undefined) {
        this.whisperConnectTimeoutMs = Math.max(1000, Math.min(120000, Math.floor(options.connectTimeoutMs)));
      }
      if (options.idleTimeoutMs !== undefined) {
        this.whisperIdleTimeoutMs = Math.max(1000, Math.min(300000, Math.floor(options.idleTimeoutMs)));
      }
      if (options.usedCustomEndpoint !== undefined) {
        this.whisperUsedCustomEndpoint = options.usedCustomEndpoint;
      }
      if (options.allowCleartextHttp !== undefined) {
        this.whisperAllowCleartextHttp = options.allowCleartextHttp;
      }
      const nextVadEnabled: boolean = options.vadEnabled !== undefined ? options.vadEnabled : this.vadEnabled;
      const nextDb: number = options.vadThresholdDb !== undefined ? options.vadThresholdDb : this.vadThresholdDb;
      const nextSilence: number = options.vadSilenceCommitMs !== undefined
        ? options.vadSilenceCommitMs
        : this.vadSilenceCommitMs;
      this.configureVad(nextVadEnabled, nextDb, nextSilence);
    }
  }

  public configureWhisperProfile(config: SpeechWhisperConfig): void {
    const opts: SpeechWhisperFallbackOptions = {
      model: config.model,
      language: config.language,
      prompt: config.prompt,
      customHeaders: config.customHeaders,
      vadEnabled: config.vadEnabled,
      vadThresholdDb: config.vadThresholdDb,
      vadSilenceCommitMs: config.vadSilenceCommitMs,
      connectTimeoutMs: config.connectTimeoutMs,
      idleTimeoutMs: config.idleTimeoutMs,
      usedCustomEndpoint: config.usedCustomEndpoint,
      allowCleartextHttp: config.allowCleartextHttp
    };
    this.configureWhisperFallback(config.endpointUrl, config.apiKey, opts);
  }

  public configureVad(
    enabled: boolean,
    thresholdDb: number = this.vadThresholdDb,
    silenceCommitMs: number = this.vadSilenceCommitMs
  ): void {
    this.vadEnabled = enabled;
    this.vadThresholdDb = thresholdDb;
    this.vadSilenceCommitMs = Math.max(100, Math.floor(silenceCommitMs));
    this.vadSegmenter = new DictationVadSegmenter({
      sampleRate: SAMPLE_RATE_HZ,
      thresholdDb: this.vadThresholdDb,
      preRollMs: 200,
      silenceCommitMs: this.vadSilenceCommitMs
    });
  }

  public getBackend(): SpeechEngineBackend {
    return this.backend;
  }

  public isRunning(): boolean {
    return this.running;
  }

  public async start(languageCode: 'zh' | 'en' = 'zh'): Promise<SpeechEngineBackend> {
    await this.stop();
    this.coreSpeechPendingBytes = new Uint8Array(0);
    this.vadSegmenter.reset();
    this.pendingVadSegments = [];
    this.languageTag = languageCode === 'en' ? 'en-US' : 'zh-CN';
    this.activeSessionId = util.generateRandomUUID(true);
    this.running = true;

    const sessionId: string = this.activeSessionId;
    const isEnglish: boolean = languageCode === 'en';
    const coreReady: boolean = !isEnglish
      ? await this.tryStartCoreSpeechKit(sessionId)
      : false;
    if (!this.running || sessionId !== this.activeSessionId) return this.backend;
    if (coreReady) {
      this.backend = SpeechEngineBackend.CORE_SPEECH_KIT;
      this.emitStatus(this.backend, AppStrings.get('speech_core_kit'));
    } else if (this.allowCloud() && this.whisperUrl.length > 0) {
      if (!this.tryStartStreamingWs(sessionId, isEnglish)) {
        this.backend = SpeechEngineBackend.WHISPER_HTTP_STREAM;
        const fallbackLabel: string = isEnglish
          ? CoreMediaStrings.speechEnFallbackWhisper(AppStrings.get('speech_fallback_whisper'))
          : AppStrings.get('speech_fallback_whisper');
        this.emitStatus(this.backend, fallbackLabel);
      }
    } else {
      this.running = false;
      this.backend = SpeechEngineBackend.IDLE;
      let idleReason: string = AppStrings.get('speech_idle');
      if (isEnglish) {
        if (!this.allowCloud()) {
          idleReason = CoreMediaStrings.speechEnCloudDisabled();
        } else {
          idleReason = CoreMediaStrings.speechEnNotConfigured();
        }
      }
      this.emitStatus(this.backend, idleReason);
      return this.backend;
    }

    if (!this.useExternalPcmSource) {
      await this.startPcmCapturer(sessionId);
    }
    return this.backend;
  }

  /**
   * Allows feeding external 16kHz mono PCM16 frames directly (e.g. from native audio mixer or tests).
   */
  public pushPcm16Frame(pcmBuffer: ArrayBuffer): void {
    if (!this.running || pcmBuffer.byteLength === 0) {
      return;
    }
    const bytes: Uint8Array = new Uint8Array(pcmBuffer);
    if (this.backend === SpeechEngineBackend.CORE_SPEECH_KIT && this.engine !== null) {
      this.writeChunksToCoreSpeechKit(bytes);
    } else if (this.backend === SpeechEngineBackend.STREAMING_WS && this.streamingSession !== null) {
      this.pushToStreamingWs(bytes);
    } else if (this.backend === SpeechEngineBackend.WHISPER_HTTP_STREAM) {
      this.appendForWhisper(bytes);
    }
  }

  public async stop(): Promise<void> {
    this.running = false;
    await this.stopPcmCapturer();

    if (this.streamingSession !== null) {
      const wsSession: StreamingSpeechSession = this.streamingSession;
      this.streamingSession = null;
      this.streamingFallbackUrl = '';
      try {
        wsSession.abort();
      } catch (err) {
        CohavoraLogger.debug(SPEECH_LOG_TAG, 'stop.abortStreamingSession', CohavoraLogger.formatSafeError(err as Object));
      }
    }

    if (this.backend === SpeechEngineBackend.WHISPER_HTTP_STREAM) {
      if (this.vadEnabled) {
        const trailingPcm: Uint8Array | null = this.vadSegmenter.flushPendingPcm();
        if (trailingPcm !== null && trailingPcm.byteLength >= 3200) {
          this.enqueueVadSegment(trailingPcm);
        }
        await this.pumpVadWhisperQueue(true);
      } else if (this.pcmBufferedBytes > 6400) {
        await this.flushWhisperBuffer(true);
      }
    }
    this.vadSegmenter.reset();
    this.pendingVadSegments = [];
    this.pcmChunks = [];
    this.pcmBufferedBytes = 0;

    const eng: speechRecognizer.SpeechRecognitionEngine | null = this.engine;
    const sid: string = this.activeSessionId;
    if (eng !== null && sid.length > 0 && this.coreSpeechPendingBytes.byteLength >= 640) {
      try {
        let pendingOffset: number = 0;
        while (this.coreSpeechPendingBytes.byteLength - pendingOffset >= 1280) {
          eng.writeAudio(sid, this.coreSpeechPendingBytes.subarray(pendingOffset, pendingOffset + 1280));
          pendingOffset += 1280;
        }
        if (this.coreSpeechPendingBytes.byteLength - pendingOffset >= 640) {
          eng.writeAudio(sid, this.coreSpeechPendingBytes.subarray(pendingOffset, pendingOffset + 640));
        }
      } catch (err) {
        CohavoraLogger.debug(SPEECH_LOG_TAG, 'stop.flushCoreSpeech', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    this.coreSpeechPendingBytes = new Uint8Array(0);

    this.engine = null;
    this.activeSessionId = '';
    this.sessionAudioBytes = 0;
    this.sessionStartedAtMs = 0;
    if (this.activeWhisperReq !== null) {
      try {
        this.activeWhisperReq.destroy();
      } catch (err) {
        CohavoraLogger.debug(SPEECH_LOG_TAG, 'stop.destroyWhisperReq', CohavoraLogger.formatSafeError(err as Object));
      }
      this.activeWhisperReq = null;
    }
    if (eng !== null) {
      await SpeechEngine.enqueueLifecycle(async (): Promise<void> => {
        try {
          if (sid.length > 0) {
            eng.finish(sid);
          }
          eng.shutdown();
        } catch (err) {
          CohavoraLogger.debug(SPEECH_LOG_TAG, 'stop.shutdownCoreSpeech', CohavoraLogger.formatSafeError(err as Object));
        }
        SpeechEngine.adjustCoreSpeechBusy(-1);
      });
    }
    this.backend = SpeechEngineBackend.IDLE;
    this.emitStatus(this.backend, AppStrings.get('speech_idle'));
  }

  private async tryStartCoreSpeechKit(sessionId: string): Promise<boolean> {
    try {
      const extra: Record<string, Object> = {};
      extra['locate'] = 'CN';
      extra['recognizerMode'] = 'long';

      const created: speechRecognizer.SpeechRecognitionEngine | null =
        await SpeechEngine.enqueueLifecycle(async (): Promise<speechRecognizer.SpeechRecognitionEngine | null> => {
          if (!this.running || this.activeSessionId !== sessionId) {
            return null;
          }
          const eng: speechRecognizer.SpeechRecognitionEngine = await speechRecognizer.createEngine({
            language: this.languageTag,
            online: 1,
            extraParams: extra
          });
          if (!this.running || this.activeSessionId !== sessionId) {
            try {
              eng.shutdown();
            } catch (err) {
              CohavoraLogger.debug(SPEECH_LOG_TAG, 'tryStartCoreSpeech.staleShutdown', CohavoraLogger.formatSafeError(err as Object));
            }
            return null;
          }
          return eng;
        });
      if (created === null) {
        return false;
      }
      SpeechEngine.adjustCoreSpeechBusy(1);
      this.engine = created;

      const listener: speechRecognizer.RecognitionListener = {
        onStart: (_sessionId: string, _eventMessage: string): void => {
          this.emitStatus(SpeechEngineBackend.CORE_SPEECH_KIT, AppStrings.get('speech_listening'));
        },
        onEvent: (_sessionId: string, _eventCode: number, _eventMessage: string): void => {},
        onResult: (_sessionId: string, result: speechRecognizer.SpeechRecognitionResult): void => {
          if (!this.running || this.activeSessionId !== _sessionId) return;
          const text: string = result.result.trim();
          if (text.length > 0 && this.transcriptCallback !== null) {
            this.transcriptCallback({
              text: text,
              isFinal: result.isFinal || result.isLast,
              language: this.languageTag,
              backend: SpeechEngineBackend.CORE_SPEECH_KIT
            });
          }
        },
        onComplete: (completedSessionId: string, _eventMessage: string): void => {
          if (
            this.running &&
            this.engine !== null &&
            this.backend === SpeechEngineBackend.CORE_SPEECH_KIT &&
            this.activeSessionId === completedSessionId
          ) {
            this.rotateCoreSpeechSession(false);
          }
        },
        onError: (_sessionId: string, errorCode: number, _errorMessage: string): void => {
          if (!this.running || this.activeSessionId !== _sessionId) {
            return;
          }
          if (errorCode === CORE_SPEECH_ERR_MAX_LENGTH) {
            this.rotateCoreSpeechSession(false);
            return;
          }
          this.handleRecognitionFailure();
        }
      };
      created.setListener(listener);

      this.startCoreSpeechListening(created, this.activeSessionId);
      return true;
    } catch (err) {
      CohavoraLogger.warn(SPEECH_LOG_TAG, 'tryStartCoreSpeech', err as Object);
      if (this.activeSessionId === sessionId && this.engine !== null) {
        const leftover: speechRecognizer.SpeechRecognitionEngine = this.engine;
        this.engine = null;
        await SpeechEngine.enqueueLifecycle(async (): Promise<void> => {
          try {
            leftover.shutdown();
          } catch (shutErr) {
            CohavoraLogger.debug(SPEECH_LOG_TAG, 'tryStartCoreSpeech.leftoverShutdown', CohavoraLogger.formatSafeError(shutErr as Object));
          }
          SpeechEngine.adjustCoreSpeechBusy(-1);
        });
      }
      return false;
    }
  }

  private rotateCoreSpeechSession(finishCurrent: boolean): void {
    const eng: speechRecognizer.SpeechRecognitionEngine | null = this.engine;
    if (!this.running || eng === null || this.backend !== SpeechEngineBackend.CORE_SPEECH_KIT) {
      return;
    }
    const prevSid: string = this.activeSessionId;
    if (finishCurrent && prevSid.length > 0) {
      try {
        eng.finish(prevSid);
      } catch (err) {
        CohavoraLogger.debug(SPEECH_LOG_TAG, 'rotateCoreSpeech.finishPrev', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    try {
      const nextSid: string = util.generateRandomUUID(true);
      this.activeSessionId = nextSid;
      this.startCoreSpeechListening(eng, nextSid);
    } catch (err) {
      CohavoraLogger.warn(SPEECH_LOG_TAG, 'rotateCoreSpeech.restart', err as Object);
      this.handleRecognitionFailure();
    }
  }

  private tryStartStreamingWs(sessionId: string, isEnglish: boolean): boolean {
    if (!this.allowCloud() || this.whisperUrl.length === 0) {
      return false;
    }
    const plan: StreamingSpeechPlan = StreamingSpeechPlanner.resolve(
      this.whisperUrl,
      this.whisperModel,
      this.whisperUsedCustomEndpoint,
      false
    );
    if (!plan.isStreamingWs || plan.wsProtocol === null || plan.unsupportedReason.length > 0) {
      return false;
    }
    const resolvedEndpoint: string = plan.resolvedUrl.length > 0 ? plan.resolvedUrl : this.whisperUrl;
    const resolvedModel: string = plan.effectiveModel.length > 0 ? plan.effectiveModel : this.whisperModel;
    const lang: string = this.whisperLanguage !== 'auto'
      ? this.whisperLanguage
      : (isEnglish ? 'en' : 'zh');
    const cfg: StreamingSpeechConfig = {
      protocol: plan.wsProtocol,
      endpointUrl: resolvedEndpoint,
      apiKey: this.whisperApiKey,
      model: resolvedModel,
      language: lang,
      prompt: this.whisperPrompt,
      customHeaders: this.whisperCustomHeaders,
      enableServerVad: this.vadEnabled,
      connectTimeoutMs: this.whisperConnectTimeoutMs,
      idleTimeoutMs: this.whisperIdleTimeoutMs,
      allowCleartextHttp: false
    };
    let createdSession: StreamingSpeechSession | null = null;
    const callbacks: StreamingSpeechCallbacks = {
      onReady: (): void => {
        if (!this.running || this.activeSessionId !== sessionId || this.backend !== SpeechEngineBackend.STREAMING_WS) {
          return;
        }
        this.emitStatus(SpeechEngineBackend.STREAMING_WS, AppStrings.get('speech_listening'));
      },
      onResult: (res: StreamingSpeechResult): void => {
        if (!this.running || this.activeSessionId !== sessionId || this.backend !== SpeechEngineBackend.STREAMING_WS) {
          return;
        }
        const cleanText: string = res.text.trim();
        if (cleanText.length > 0 && this.transcriptCallback !== null) {
          this.transcriptCallback({
            text: cleanText,
            isFinal: res.isFinal,
            language: this.languageTag,
            backend: SpeechEngineBackend.STREAMING_WS
          });
        }
      },
      onError: (safeError: string): void => {
        if (!this.running || this.activeSessionId !== sessionId || this.backend !== SpeechEngineBackend.STREAMING_WS) {
          return;
        }
        if (this.streamingSession === createdSession) {
          this.streamingSession = null;
        }
        const fallbackHttp: string = this.streamingFallbackUrl;
        this.streamingFallbackUrl = '';
        if (this.allowCloud() && fallbackHttp.length > 0) {
          this.backend = SpeechEngineBackend.WHISPER_HTTP_STREAM;
          this.emitStatus(this.backend, AppStrings.get('speech_fallback_whisper'));
        } else {
          this.emitStatus(SpeechEngineBackend.STREAMING_WS, safeError);
        }
      },
      onFinished: (): void => {
        if (this.streamingSession === createdSession) {
          this.streamingSession = null;
        }
      }
    };
    createdSession = new StreamingSpeechSession(cfg, callbacks);
    this.streamingSession = createdSession;
    this.streamingFallbackUrl = plan.fallbackUrl;
    this.backend = SpeechEngineBackend.STREAMING_WS;
    const statusLabel: string = isEnglish
      ? CoreMediaStrings.speechEnFallbackWhisper(AppStrings.get('speech_fallback_whisper'))
      : AppStrings.get('speech_fallback_whisper');
    this.emitStatus(this.backend, statusLabel);
    createdSession.start();
    return true;
  }

  private pushToStreamingWs(bytes: Uint8Array): void {
    const session: StreamingSpeechSession | null = this.streamingSession;
    if (session === null || !this.allowCloud()) {
      return;
    }
    if (this.audioLevelCallback !== null) {
      const rms: number = StreamingSpeechSession.computeLePcm16Rms(bytes);
      this.audioLevelCallback(Math.min(1, rms * 3.0), rms > 0.012);
    }
    session.pushPcm16Bytes(bytes, SAMPLE_RATE_HZ);
  }

  private handleRecognitionFailure(): void {
    if (this.allowCloud() && this.whisperUrl.length > 0) {
      const isEnglish: boolean = this.languageTag.toLowerCase().startsWith('en');
      if (!this.tryStartStreamingWs(this.activeSessionId, isEnglish)) {
        this.backend = SpeechEngineBackend.WHISPER_HTTP_STREAM;
        this.emitStatus(this.backend, AppStrings.get('speech_fallback_whisper'));
      }
    } else {
      this.stop().catch((err: Object): void => {
        CohavoraLogger.warn(SPEECH_LOG_TAG, 'handleRecognitionFailure.stop', err);
      });
    }
  }

  private startCoreSpeechListening(
    eng: speechRecognizer.SpeechRecognitionEngine,
    sessionId: string
  ): void {
    this.sessionAudioBytes = 0;
    this.sessionStartedAtMs = Date.now();
    const audioInfo: speechRecognizer.AudioInfo = {
      audioType: 'pcm',
      sampleRate: SAMPLE_RATE_HZ,
      soundChannel: CHANNELS,
      sampleBit: 16
    };
    const startExtra: Record<string, Object> = {};
    startExtra['recognitionMode'] = 0;
    startExtra['vadBegin'] = 2000;
    startExtra['vadEnd'] = 3000;
    startExtra['maxAudioDuration'] = 3600000;

    eng.startListening({
      sessionId: sessionId,
      audioInfo: audioInfo,
      extraParams: startExtra
    });
  }

  private writeChunksToCoreSpeechKit(bytes: Uint8Array): void {
    const eng: speechRecognizer.SpeechRecognitionEngine | null = this.engine;
    if (eng === null || this.activeSessionId.length === 0) {
      return;
    }
    let combined: Uint8Array;
    if (this.coreSpeechPendingBytes.byteLength > 0) {
      combined = new Uint8Array(this.coreSpeechPendingBytes.byteLength + bytes.byteLength);
      combined.set(this.coreSpeechPendingBytes, 0);
      combined.set(bytes, this.coreSpeechPendingBytes.byteLength);
    } else {
      combined = bytes;
    }
    const chunkSize: number = 1280;
    let offset: number = 0;
    while (offset + chunkSize <= combined.byteLength) {
      if (
        this.sessionAudioBytes >= CORE_SPEECH_ROTATE_BYTES ||
        (this.sessionStartedAtMs > 0 && Date.now() - this.sessionStartedAtMs >= CORE_SPEECH_ROTATE_MS)
      ) {
        this.rotateCoreSpeechSession(true);
        if (this.engine === null || this.backend !== SpeechEngineBackend.CORE_SPEECH_KIT) {
          return;
        }
      }
      const slice: Uint8Array = combined.subarray(offset, offset + chunkSize);
      try {
        eng.writeAudio(this.activeSessionId, slice);
        this.sessionAudioBytes += slice.byteLength;
      } catch (err) {
        CohavoraLogger.warn(SPEECH_LOG_TAG, 'writeChunksToCoreSpeech', err as Object);
        this.coreSpeechPendingBytes = new Uint8Array(0);
        this.handleRecognitionFailure();
        if (this.backend === SpeechEngineBackend.STREAMING_WS && this.streamingSession !== null) {
          this.pushToStreamingWs(combined.subarray(offset));
        } else if (this.backend === SpeechEngineBackend.WHISPER_HTTP_STREAM) {
          this.appendForWhisper(combined.subarray(offset));
        }
        return;
      }
      offset += chunkSize;
    }
    this.coreSpeechPendingBytes = offset < combined.byteLength
      ? combined.slice(offset)
      : new Uint8Array(0);
  }

  private appendForWhisper(bytes: Uint8Array): void {
    if (!this.allowCloud()) {
      return;
    }
    if (this.vadEnabled) {
      const outcome: DictationVadOutcome = this.vadSegmenter.pushPcm16Bytes(bytes);
      if (this.audioLevelCallback !== null) {
        this.audioLevelCallback(outcome.audioLevel, outcome.isSpeaking);
      }
      const segments: Array<Uint8Array> | undefined = outcome.completedSegments;
      if (segments !== undefined && segments.length > 0) {
        for (let i: number = 0; i < segments.length; i++) {
          this.enqueueVadSegment(segments[i]);
        }
        if (!this.whisperUploading && this.whisperPumpPromise === null) {
          this.pumpVadWhisperQueue(false).catch((err: Object): void => {
            CohavoraLogger.warn(SPEECH_LOG_TAG, 'appendForWhisper.pumpVad', err);
          });
        }
      }
      return;
    }
    const copy: Uint8Array = new Uint8Array(bytes.byteLength);
    copy.set(bytes);
    this.pcmChunks.push(copy);
    this.pcmBufferedBytes += copy.byteLength;
    if (this.pcmBufferedBytes >= WHISPER_FLUSH_BYTES && !this.whisperUploading) {
      this.flushWhisperBuffer(false).catch((err: Object): void => {
        CohavoraLogger.warn(SPEECH_LOG_TAG, 'appendForWhisper.flush', err);
      });
    }
  }

  private enqueueVadSegment(pcmBytes: Uint8Array): void {
    if (pcmBytes.byteLength === 0) {
      return;
    }
    if (this.pendingVadSegments.length >= MAX_PENDING_VAD_SEGMENTS) {
      this.pendingVadSegments.shift();
    }
    this.pendingVadSegments.push(pcmBytes);
  }

  private async pumpVadWhisperQueue(isFinalFlush: boolean): Promise<void> {
    if (this.whisperPumpPromise !== null) {
      await this.whisperPumpPromise;
      if (this.pendingVadSegments.length === 0) {
        return;
      }
    }
    if (this.whisperUrl.length === 0 || this.pendingVadSegments.length === 0) {
      return;
    }
    const runPump = async (): Promise<void> => {
      const sessionId: string = this.activeSessionId;
      while (this.pendingVadSegments.length > 0) {
        if (!this.allowCloud() || this.activeSessionId !== sessionId || sessionId.length === 0) {
          break;
        }
        const segment: Uint8Array | undefined = this.pendingVadSegments.shift();
        if (segment === undefined || segment.byteLength === 0) {
          continue;
        }
        await this.uploadWhisperPcmChunks([segment], segment.byteLength, isFinalFlush, sessionId);
      }
    };
    const pumpTask: Promise<void> = runPump().finally((): void => {
      if (this.whisperPumpPromise === pumpTask) {
        this.whisperPumpPromise = null;
      }
    });
    this.whisperPumpPromise = pumpTask;
    await pumpTask;
  }

  private async flushWhisperBuffer(isFinalFlush: boolean): Promise<void> {
    if (this.whisperUrl.length === 0 || this.pcmBufferedBytes === 0 || this.whisperUploading) {
      return;
    }
    const sessionId: string = this.activeSessionId;
    const chunksToSend: Array<Uint8Array> = this.pcmChunks;
    const totalPcmBytes: number = this.pcmBufferedBytes;
    this.pcmChunks = [];
    this.pcmBufferedBytes = 0;
    await this.uploadWhisperPcmChunks(chunksToSend, totalPcmBytes, isFinalFlush, sessionId);
  }

  private async uploadWhisperPcmChunks(
    chunksToSend: Array<Uint8Array>,
    totalPcmBytes: number,
    isFinalFlush: boolean,
    sessionId: string
  ): Promise<void> {
    if (this.whisperUrl.length === 0 || totalPcmBytes === 0 || this.whisperUploading) {
      return;
    }
    this.whisperUploading = true;
    try {
      let wavBuffer: ArrayBuffer;
      try {
        const rawChunks: Array<ArrayBuffer> = [];
        for (let i: number = 0; i < chunksToSend.length; i++) {
          const chunk: Uint8Array = chunksToSend[i];
          if (chunk.byteOffset === 0 && chunk.byteLength === chunk.buffer.byteLength) {
            rawChunks.push(chunk.buffer as ArrayBuffer);
          } else {
            rawChunks.push(chunk.buffer.slice(chunk.byteOffset, chunk.byteOffset + chunk.byteLength));
          }
        }
        const task: taskpool.Task = new taskpool.Task(buildWavFileTask, rawChunks, totalPcmBytes);
        task.setTransferList([]);
        const taskResult: Object = await taskpool.execute(task);
        wavBuffer = taskResult as ArrayBuffer;
      } catch (_taskErr) {
        wavBuffer = this.buildWavFile(chunksToSend, totalPcmBytes);
      }

      const effectiveModel: string = this.whisperModel.trim().length > 0 ? this.whisperModel.trim() : 'whisper-1';
      const explicitLang: string = this.whisperLanguage.trim();
      const effectiveLang: string = explicitLang.length > 0 && explicitLang.toLowerCase() !== 'auto'
        ? explicitLang
        : (this.languageTag.startsWith('en') ? 'en' : 'zh');

      if (!this.allowCloud() || this.activeSessionId !== sessionId) {
        return;
      }
      const res: SpeechTranscriptionResult = await VoiceSpeechSupport.transcribeAudioMultiProtocol({
        endpoint: this.whisperUrl,
        apiKey: this.whisperApiKey,
        model: effectiveModel,
        languageTag: effectiveLang.length > 0 ? effectiveLang : this.languageTag,
        prompt: this.whisperPrompt,
        customHeaders: this.whisperCustomHeaders,
        wavBytes: new Uint8Array(wavBuffer),
        usedCustomEndpoint: this.whisperUsedCustomEndpoint,
        allowCleartextHttp: this.whisperAllowCleartextHttp,
        connectTimeoutMs: this.whisperConnectTimeoutMs,
        idleTimeoutMs: this.whisperIdleTimeoutMs,
        onHandle: (r: http.HttpRequest | null) => {
          this.activeWhisperReq = r;
        }
      });
      if (!this.allowCloud() || this.activeSessionId !== sessionId) {
        return;
      }
      if (res.ok) {
        const cleanText: string = VoiceSpeechSupport.sanitizeRecognizedText(res.text);
        if (cleanText.length > 0 && this.transcriptCallback !== null) {
          this.transcriptCallback({
            text: cleanText,
            isFinal: isFinalFlush || true,
            language: effectiveLang.length > 0 ? effectiveLang : this.languageTag,
            backend: SpeechEngineBackend.WHISPER_HTTP_STREAM
          });
        }
      } else {
        const safeErr: string = res.errorMessage.trim().length > 0
          ? res.errorMessage
          : VoiceSpeechSupport.formatTranscriptionHttpError(
              res.statusCode,
              '',
              this.whisperUsedCustomEndpoint,
              this.whisperApiKey
            );
        this.emitStatus(SpeechEngineBackend.WHISPER_HTTP_STREAM, safeErr);
      }
    } catch (_err) {
      const rawMsg: string = _err instanceof Error ? _err.message : String(_err);
      const redacted: string = SafeLogRedactor.redactText(rawMsg);
      const safeStatusErr: string = VoiceSpeechSupport.formatTranscriptionHttpError(
        0,
        redacted,
        this.whisperUsedCustomEndpoint,
        this.whisperApiKey
      );
      if (this.activeSessionId === sessionId) {
        this.emitStatus(SpeechEngineBackend.WHISPER_HTTP_STREAM, safeStatusErr);
      }
    } finally {
      this.whisperUploading = false;
      this.activeWhisperReq = null;
    }
  }

  private buildWavFile(chunks: Array<Uint8Array>, totalPcmBytes: number): ArrayBuffer {
    const buffer: ArrayBuffer = new ArrayBuffer(44 + totalPcmBytes);
    const view: DataView = new DataView(buffer);
    const outBytes: Uint8Array = new Uint8Array(buffer);

    this.writeAscii(view, 0, 'RIFF');
    view.setUint32(4, 36 + totalPcmBytes, true);
    this.writeAscii(view, 8, 'WAVE');
    this.writeAscii(view, 12, 'fmt ');
    view.setUint32(16, 16, true);
    view.setUint16(20, 1, true); // PCM
    view.setUint16(22, CHANNELS, true);
    view.setUint32(24, SAMPLE_RATE_HZ, true);
    view.setUint32(28, SAMPLE_RATE_HZ * CHANNELS * 2, true);
    view.setUint16(32, CHANNELS * 2, true);
    view.setUint16(34, 16, true);
    this.writeAscii(view, 36, 'data');
    view.setUint32(40, totalPcmBytes, true);

    let offset: number = 44;
    for (let i: number = 0; i < chunks.length; i++) {
      outBytes.set(chunks[i], offset);
      offset += chunks[i].byteLength;
    }
    return buffer;
  }

  private writeAscii(view: DataView, offset: number, text: string): void {
    for (let i: number = 0; i < text.length; i++) {
      view.setUint8(offset + i, text.charCodeAt(i));
    }
  }

  private async startPcmCapturer(sessionId: string): Promise<void> {
    try {
      const streamInfo: audio.AudioStreamInfo = {
        samplingRate: audio.AudioSamplingRate.SAMPLE_RATE_16000,
        channels: audio.AudioChannel.CHANNEL_1,
        sampleFormat: audio.AudioSampleFormat.SAMPLE_FORMAT_S16LE,
        encodingType: audio.AudioEncodingType.ENCODING_TYPE_RAW
      };
      const capturerInfo: audio.AudioCapturerInfo = {
        source: audio.SourceType.SOURCE_TYPE_VOICE_RECOGNITION,
        capturerFlags: 0
      };
      const cap: audio.AudioCapturer = await audio.createAudioCapturer({
        streamInfo: streamInfo,
        capturerInfo: capturerInfo
      });
      if (!this.running || sessionId !== this.activeSessionId) {
        await cap.release();
        return;
      }
      this.capturer = cap;
      cap.on('readData', this.onCapturerReadData);
      await cap.start();
    } catch (err) {
      CohavoraLogger.warn(SPEECH_LOG_TAG, 'startPcmCapturer', err as Object);
    }
  }

  private async stopPcmCapturer(): Promise<void> {
    const cap: audio.AudioCapturer | null = this.capturer;
    this.capturer = null;
    if (cap !== null) {
      try {
        cap.off('readData', this.onCapturerReadData);
      } catch (err) {
        CohavoraLogger.debug(SPEECH_LOG_TAG, 'stopPcmCapturer.offReadData', CohavoraLogger.formatSafeError(err as Object));
      }
      try {
        await cap.stop();
      } catch (err) {
        CohavoraLogger.debug(SPEECH_LOG_TAG, 'stopPcmCapturer.stop', CohavoraLogger.formatSafeError(err as Object));
      }
      try {
        await cap.release();
      } catch (err) {
        CohavoraLogger.debug(SPEECH_LOG_TAG, 'stopPcmCapturer.release', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  private emitStatus(backend: SpeechEngineBackend, message: string): void {
    if (this.statusCallback !== null) {
      this.statusCallback(backend, message);
    }
  }
}
