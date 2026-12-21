// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { http } from '@kit.NetworkKit';
import {
  CohavoraLogger,
  KernelConnectionState,
  KernelNativeBridge,
  NativeCaptionPublishOptions
} from 'core_kernel';
import {
  AiAgentProfile,
  AiProtocolDialect,
  createDefaultAiAgentProfile
} from 'core_model';
import {
  LiveKitJoinCredentials,
  SafeLogRedactor
} from 'core_network';
import { AiModelCapabilitiesResolver } from './AiModelCapabilities';
import {
  AiEndpointResolver,
  AiStreamingTransport,
  StreamCompletedMessage,
  TurnPayload,
  TurnRole
} from './AiStreamingTransport';
import { SafeAiHttpHelper } from './SafeAiHttpHelper';

const LOG_TAG: string = 'RoomCaptionAgent';

export interface RoomAgentTranslationConfig {
  endpointUrl: string;
  apiKey: string;
  model: string;
  targetLanguage: string;
  protocol?: AiProtocolDialect;
  systemPrompt?: string;
  customHeaders?: Record<string, string>;
  connectTimeoutMs?: number;
  idleTimeoutMs?: number;
}

export interface RoomAgentTranslationJob {
  epoch: number;
  revision: number;
  speakerIdentity: string;
  trackSid: string;
  segmentId: string;
  sourceText: string;
  sourceLanguage: string;
  isLocal: boolean;
  targetLanguage: string;
}

export type TranslationDeliveredCallback = (
  job: RoomAgentTranslationJob,
  translatedText: string,
  degraded: boolean
) => void;

export type TranslationDegradedCallback = (reason: string) => void;

const MAX_IN_FLIGHT_TRANSLATIONS: number = 2;
const MAX_PENDING_TRANSLATIONS: number = 12;
const MAX_CONSECUTIVE_TRANSLATION_FAILURES: number = 3;
const MAX_TRANSLATED_CHARS: number = 1024;
const TARGET_LANGUAGE_REGEX: RegExp = /^[a-zA-Z]{2,8}(?:-[a-zA-Z0-9]{2,8})?$/;

/**
 * Validates AI provider URLs across all 4 protocols (HTTPS or loopback HTTP without embedded
 * credentials or unexpected query/fragment) and executes real-time live caption translation.
 */
export class MeetingCaptionTranslator {
  public static resolveChatCompletionsUrl(rawEndpoint: string): string {
    try {
      return AiEndpointResolver.resolveChatCompletionsUrl(rawEndpoint);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'resolveChatCompletionsUrl', CohavoraLogger.formatSafeError(err as Object));
      return '';
    }
  }

  public static resolveEndpointUrl(cfg: RoomAgentTranslationConfig): string {
    try {
      const profile: AiAgentProfile = MeetingCaptionTranslator.toAgentProfile(cfg);
      return AiEndpointResolver.resolveEndpointUrl(profile, false);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'resolveEndpointUrl', CohavoraLogger.formatSafeError(err as Object));
      return '';
    }
  }

  public static isValidTargetLanguage(code: string): boolean {
    const clean: string = code.trim();
    return clean.length > 0 && TARGET_LANGUAGE_REGEX.test(clean);
  }

  public static validateConfig(cfg: RoomAgentTranslationConfig | null): boolean {
    if (cfg === null) {
      return false;
    }
    if (!MeetingCaptionTranslator.isValidTargetLanguage(cfg.targetLanguage) || cfg.model.trim().length === 0) {
      return false;
    }
    const profile: AiAgentProfile = MeetingCaptionTranslator.toAgentProfile(cfg);
    return AiStreamingTransport.isValidProfileConfig(profile, cfg.apiKey);
  }

  public static hasSafeUrlPath(afterScheme: string): boolean {
    const slashIdx: number = afterScheme.indexOf('/');
    const host: string = slashIdx >= 0 ? afterScheme.substring(0, slashIdx) : afterScheme;
    if (host.trim().length === 0) {
      return false;
    }
    const path: string = slashIdx >= 0 ? afterScheme.substring(slashIdx) : '/';
    return SafeAiHttpHelper.hasSafePath(path);
  }

  public static languageDisplayName(code: string): string {
    const clean: string = code.trim();
    const lower: string = clean.toLowerCase();
    if (lower === 'zh' || lower === 'zh-cn' || lower === 'zh-hans') {
      return 'Simplified Chinese (zh-CN)';
    }
    if (lower === 'zh-tw' || lower === 'zh-hk' || lower === 'zh-hant') {
      return 'Traditional Chinese (zh-TW)';
    }
    if (lower === 'en') {
      return 'English';
    }
    if (lower === 'ja') {
      return 'Japanese';
    }
    if (lower === 'ko') {
      return 'Korean';
    }
    if (lower === 'fr') {
      return 'French';
    }
    if (lower === 'de') {
      return 'German';
    }
    if (lower === 'es') {
      return 'Spanish';
    }
    return clean;
  }

  public static buildSystemPrompt(targetLanguage: string, customPrompt: string = ''): string {
    const langName: string = MeetingCaptionTranslator.languageDisplayName(targetLanguage);
    const trimmedCustom: string = customPrompt.trim().slice(0, 4000);
    if (trimmedCustom.length === 0) {
      return (
        'You are a real-time meeting caption translator. Translate the user\'s spoken transcript ' +
        `accurately and concisely into ${langName}. Output ONLY the translated text without quotes, notes, ` +
        `speaker prefixes, or explanations. If the input is already in ${langName}, return it cleanly as-is.`
      );
    }
    const hasPlaceholder: boolean =
      /\{target_language\}/i.test(trimmedCustom) ||
      /\{language\}/i.test(trimmedCustom);
    let resolved: string = trimmedCustom
      .replace(/\{target_language\}/gi, langName)
      .replace(/\{language\}/gi, langName);
    if (!hasPlaceholder && langName.length > 0) {
      resolved = `${resolved}\nTarget language: ${langName}`;
    }
    return resolved;
  }

  private static toAgentProfile(config: RoomAgentTranslationConfig): AiAgentProfile {
    const profile: AiAgentProfile = createDefaultAiAgentProfile('caption_translator');
    profile.protocol = config.protocol ?? AiProtocolDialect.OPENAI_CHAT_SSE;
    profile.endpointUrl = config.endpointUrl.trim();
    profile.model = config.model.trim();
    profile.temperature = 0.1;
    if (config.customHeaders !== undefined) {
      profile.customHeaders = AiModelCapabilitiesResolver.validateAndSanitizeCustomHeaders(
        config.customHeaders
      );
    }
    profile.connectTimeoutMs = config.connectTimeoutMs !== undefined
      ? Math.max(1000, Math.min(120000, Math.floor(config.connectTimeoutMs)))
      : 8000;
    profile.idleTimeoutMs = config.idleTimeoutMs !== undefined
      ? Math.max(1000, Math.min(300000, Math.floor(config.idleTimeoutMs)))
      : 15000;
    return profile;
  }

  public static async translate(
    config: RoomAgentTranslationConfig,
    sourceText: string,
    sourceLanguage: string,
    activeRequests?: Set<http.HttpRequest>
  ): Promise<string> {
    if (!MeetingCaptionTranslator.validateConfig(config)) {
      throw new Error('Invalid HTTPS or loopback translation configuration');
    }
    const cleanSource: string = SafeLogRedactor.redactText(sourceText).trim().slice(0, 1024);
    if (cleanSource.length === 0) {
      return '';
    }

    let trackedReq: http.HttpRequest | null = null;
    try {
      const profile: AiAgentProfile = MeetingCaptionTranslator.toAgentProfile(config);
      const sysPrompt: string = MeetingCaptionTranslator.buildSystemPrompt(
        config.targetLanguage,
        config.systemPrompt ?? ''
      );
      const srcTag: string = sourceLanguage.trim().length > 0 ? `[${sourceLanguage.trim()}] ` : '';
      const userTurn: TurnPayload = {
        role: TurnRole.USER,
        content: `${srcTag}${cleanSource}`
      };

      const completed: StreamCompletedMessage = await AiStreamingTransport.executeNonStreaming(
        profile,
        config.apiKey,
        sysPrompt,
        [userTurn],
        null,
        (r: http.HttpRequest | null): void => {
          if (r !== null) {
            trackedReq = r;
            activeRequests?.add(r);
          } else if (trackedReq !== null) {
            activeRequests?.delete(trackedReq);
            trackedReq = null;
          }
        }
      );
      const sanitized: string = SafeLogRedactor.redactText(completed.content).trim();
      return sanitized.slice(0, MAX_TRANSLATED_CHARS);
    } catch (err) {
      const msg: string = SafeLogRedactor.redactText(err instanceof Error ? err.message : String(err));
      throw new Error(msg);
    } finally {
      if (trackedReq !== null) {
        activeRequests?.delete(trackedReq);
      }
    }
  }
}

/**
 * Bounded translation worker queue: max 2 concurrent requests, max 12 queued jobs (FIFO oldest
 * eviction without circuit-breaking), and 3-failure / HTTP 401/403 auth-failure circuit breaker.
 */
export class RoomAgentTranslationQueue {
  private config: RoomAgentTranslationConfig | null = null;
  private onDelivered: TranslationDeliveredCallback | null = null;
  private onDegraded: TranslationDegradedCallback | null = null;
  private pending: Array<RoomAgentTranslationJob> = [];
  private inFlight: number = 0;
  private consecutiveFailures: number = 0;
  private degraded: boolean = false;
  private activeRequests: Set<http.HttpRequest> = new Set<http.HttpRequest>();
  private generation: number = 0;

  public configure(
    cfg: RoomAgentTranslationConfig | null,
    onDelivered: TranslationDeliveredCallback,
    onDegraded?: TranslationDegradedCallback
  ): void {
    this.stop();
    this.config = cfg;
    this.onDelivered = onDelivered;
    this.onDegraded = onDegraded ?? null;
    this.degraded = false;
    this.consecutiveFailures = 0;
  }

  public isActive(): boolean {
    return this.config !== null && MeetingCaptionTranslator.validateConfig(this.config);
  }

  public isDegraded(): boolean {
    return this.degraded;
  }

  public enqueue(job: RoomAgentTranslationJob): void {
    if (!this.isActive() || this.onDelivered === null) {
      this.onDelivered?.(job, '', false);
      return;
    }
    if (this.degraded) {
      this.onDelivered(job, '', true);
      return;
    }
    while (this.pending.length >= MAX_PENDING_TRANSLATIONS) {
      const dropped: RoomAgentTranslationJob | undefined = this.pending.shift();
      if (dropped !== undefined) {
        this.onDelivered(dropped, '', false);
      }
    }
    this.pending.push(job);
    this.pump();
  }

  public stop(): void {
    this.generation += 1;
    this.pending = [];
    this.inFlight = 0;
    this.consecutiveFailures = 0;
    this.degraded = false;
    this.activeRequests.forEach((req: http.HttpRequest) => {
      try {
        req.destroy();
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'translationQueue.stopDestroy', CohavoraLogger.formatSafeError(err as Object));
      }
    });
    this.activeRequests.clear();
  }

  private static isAuthFailureMessage(message: string): boolean {
    return /(?:^|\b)HTTP\s*(?:401|403)\b/i.test(message);
  }

  private handleTranslationFailure(
    job: RoomAgentTranslationJob,
    deliveredCb: TranslationDeliveredCallback,
    rawReason: string,
    isAuthFailure: boolean
  ): void {
    this.consecutiveFailures = isAuthFailure
      ? MAX_CONSECUTIVE_TRANSLATION_FAILURES
      : this.consecutiveFailures + 1;
    if (this.consecutiveFailures >= MAX_CONSECUTIVE_TRANSLATION_FAILURES) {
      this.degraded = true;
      const remaining: Array<RoomAgentTranslationJob> = this.pending.slice();
      this.pending = [];
      const safeReason: string = SafeLogRedactor.redactText(rawReason).trim();
      this.onDegraded?.(safeReason);
      deliveredCb(job, '', true);
      for (let i: number = 0; i < remaining.length; i++) {
        deliveredCb(remaining[i], '', false);
      }
      return;
    }
    deliveredCb(job, '', false);
    this.pump();
  }

  private pump(): void {
    while (!this.degraded && this.inFlight < MAX_IN_FLIGHT_TRANSLATIONS && this.pending.length > 0) {
      const next: RoomAgentTranslationJob | undefined = this.pending.shift();
      if (next === undefined) {
        break;
      }
      const cfg: RoomAgentTranslationConfig | null = this.config;
      const deliveredCb: TranslationDeliveredCallback | null = this.onDelivered;
      if (cfg === null || deliveredCb === null) {
        break;
      }
      const myGen: number = this.generation;
      this.inFlight += 1;
      MeetingCaptionTranslator.translate(
        cfg,
        next.sourceText,
        next.sourceLanguage,
        this.activeRequests
      )
        .then((translated: string) => {
          if (myGen !== this.generation) {
            return;
          }
          this.inFlight = Math.max(0, this.inFlight - 1);
          if (translated.trim().length > 0) {
            this.consecutiveFailures = 0;
            deliveredCb(next, translated, false);
            this.pump();
            return;
          }
          this.handleTranslationFailure(next, deliveredCb, 'Empty translation response.', false);
        })
        .catch((err: Object) => {
          if (myGen !== this.generation) {
            return;
          }
          this.inFlight = Math.max(0, this.inFlight - 1);
          const errStr: string = err instanceof Error ? err.message : String(err);
          const isAuth: boolean = RoomAgentTranslationQueue.isAuthFailureMessage(errStr);
          this.handleTranslationFailure(next, deliveredCb, errStr, isAuth);
        });
    }
  }
}

export class RoomCaptionAgentController {
  private agentRoomHandle: number = 0;
  private connected: boolean = false;
  private activeSessionSeq: number = 0;
  private readonly translationQueue: RoomAgentTranslationQueue = new RoomAgentTranslationQueue();

  public isConnected(): boolean {
    return this.connected && this.agentRoomHandle > 0;
  }

  public isTranslationActive(): boolean {
    return this.translationQueue.isActive();
  }

  public reconfigureTranslation(
    translationConfig: RoomAgentTranslationConfig | null,
    onTranslationDelivered: TranslationDeliveredCallback,
    onTranslationDegraded: TranslationDegradedCallback
  ): void {
    this.translationQueue.configure(
      translationConfig,
      onTranslationDelivered,
      onTranslationDegraded
    );
  }

  public start(
    credentials: LiveKitJoinCredentials,
    translationConfig: RoomAgentTranslationConfig | null,
    onTranslationDelivered: TranslationDeliveredCallback,
    onTranslationDegraded: TranslationDegradedCallback,
    onAgentConnected: () => void,
    onAgentFailed: (reason: string) => void
  ): void {
    this.stop();
    if (credentials.e2eeRequired) {
      onAgentFailed('Room caption agent is disabled in strict E2EE meetings');
      return;
    }
    this.activeSessionSeq += 1;
    const seq: number = this.activeSessionSeq;
    this.translationQueue.configure(
      translationConfig,
      onTranslationDelivered,
      onTranslationDegraded
    );

    try {
      const handle: number = KernelNativeBridge.roomCreate({
        onConnectionState: (state: number, _reason: number, message: string): void => {
          if (seq !== this.activeSessionSeq || handle !== this.agentRoomHandle) {
            return;
          }
          if (state === KernelConnectionState.CONNECTED) {
            try {
              KernelNativeBridge.roomPrepareCaptionAgent(handle);
              this.connected = true;
              onAgentConnected();
            } catch (err) {
              const detail: string = err instanceof Error ? err.message : String(err);
              this.stop();
              onAgentFailed(detail);
            }
          } else if (state === KernelConnectionState.FAILED || state === KernelConnectionState.DISCONNECTED) {
            const wasConnected: boolean = this.connected;
            this.stop();
            if (!wasConnected || state === KernelConnectionState.FAILED) {
              onAgentFailed(message.length > 0 ? message : 'Caption agent disconnected');
            }
          }
        }
      });
      this.agentRoomHandle = handle;
      KernelNativeBridge.roomConnectAsync(handle, {
        url: credentials.livekitUrl,
        token: credentials.livekitToken,
        connectTimeoutMs: 12000,
        autoSubscribe: false,
        adaptiveStream: false,
        dynacast: false
      });
    } catch (err) {
      this.stop();
      onAgentFailed(err instanceof Error ? err.message : String(err));
    }
  }

  public publishCaption(options: NativeCaptionPublishOptions): boolean {
    if (!this.connected || this.agentRoomHandle <= 0) {
      return false;
    }
    try {
      KernelNativeBridge.roomPublishAgentCaptionEx(this.agentRoomHandle, options);
      return true;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'publishCaption', err as Object);
      return false;
    }
  }

  public enqueueTranslation(job: RoomAgentTranslationJob): void {
    this.translationQueue.enqueue(job);
  }

  public stop(): void {
    this.activeSessionSeq += 1;
    this.connected = false;
    this.translationQueue.stop();
    const h: number = this.agentRoomHandle;
    this.agentRoomHandle = 0;
    if (h > 0) {
      try {
        KernelNativeBridge.roomDisconnect(h);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stop.roomDisconnect', CohavoraLogger.formatSafeError(err as Object));
      }
      try {
        KernelNativeBridge.roomDestroy(h);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stop.roomDestroy', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }
}
