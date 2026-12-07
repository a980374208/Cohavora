// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessError, deviceInfo } from '@kit.BasicServicesKit';
import { speechRecognizer } from '@kit.CoreSpeechKit';
import { http, webSocket } from '@kit.NetworkKit';
import { util } from '@kit.ArkTS';
import { AppStrings, CopilotProbeResultUi } from 'core_model';
import { JsonFieldReader, SafeLogRedactor } from 'core_network';
import {
  AiModelCapabilitiesResolver,
  AppliedCustomHeaderFlags,
  isAllowedSpeechEndpointUri,
  resolveDashScopeMultimodalGenerationUrl,
  resolveSpeechChatCompletionsUrl,
  toHttpEquivalentUriString
} from './AiModelCapabilities';
import { SafeAiHttpHelper } from './SafeAiHttpHelper';
import { SpeechProbeAudio } from './SpeechProbeAudio';

export enum StreamingSpeechProtocol {
  DASHSCOPE_QWEN_REALTIME_WS = 'dashscope_qwen_realtime_ws',
  DASHSCOPE_INFERENCE_WS = 'dashscope_inference_ws',
  OPENAI_REALTIME_WS = 'openai_realtime_ws'
}

export enum SpeechWireProtocol {
  MULTIPART_TRANSCRIPTIONS = 'multipart_transcriptions',
  CHAT_COMPLETIONS_INPUT_AUDIO = 'chat_completions_input_audio',
  DASHSCOPE_MULTIMODAL_GENERATION = 'dashscope_multimodal_generation',
  DASHSCOPE_QWEN_REALTIME_WS = 'dashscope_qwen_realtime_ws',
  DASHSCOPE_INFERENCE_WS = 'dashscope_inference_ws',
  OPENAI_REALTIME_WS = 'openai_realtime_ws'
}

export enum SpeechModelClass {
  TTS_ONLY = 'tts_only',
  REALTIME_STREAM = 'realtime_stream',
  ASYNC_FILETRANS = 'async_filetrans',
  AUDIO_UNDERSTANDING = 'audio_understanding',
  SYNC_CHAT_INPUT_AUDIO = 'sync_chat_input_audio',
  SYNC_MULTIPART = 'sync_multipart',
  UNKNOWN = 'unknown'
}

export interface SpeechModelClassification {
  kind: SpeechModelClass;
  dedicatedAsr: boolean;
  usableForSyncHttp: boolean;
}

export enum SystemSpeechCapabilityStatus {
  STANDARD = 'standard',
  ON_DEVICE = 'on_device',
  UNAVAILABLE = 'unavailable'
}

export interface StreamingSpeechPlan {
  protocol: SpeechWireProtocol;
  wsProtocol: StreamingSpeechProtocol | null;
  isStreamingWs: boolean;
  resolvedUrl: string;
  effectiveModel: string;
  fallbackUrl: string;
  dedicatedAsr: boolean;
  unsupportedReason: string;
  allowCleartextHttp: boolean;
}

export interface StreamingSpeechConfig {
  protocol: StreamingSpeechProtocol;
  endpointUrl: string;
  apiKey: string;
  model: string;
  language?: string;
  prompt?: string;
  customHeaders?: Record<string, string>;
  enableServerVad?: boolean;
  connectTimeoutMs?: number;
  idleTimeoutMs?: number;
  allowCleartextHttp?: boolean;
}

export interface StreamingSpeechResult {
  segmentId: string;
  text: string;
  isFinal: boolean;
}

export interface StreamingSpeechCallbacks {
  onReady?: () => void;
  onResult?: (result: StreamingSpeechResult) => void;
  onError?: (safeError: string) => void;
  onFinished?: () => void;
}

export interface TranscribeAudioOptions {
  endpoint: string;
  apiKey: string;
  model: string;
  languageTag?: string;
  prompt?: string;
  customHeaders?: Record<string, string>;
  wavBytes?: Uint8Array;
  pcm16kSamples?: Int16Array;
  sampleRateHz?: number;
  usedCustomEndpoint?: boolean;
  allowCleartextHttp?: boolean;
  connectTimeoutMs?: number;
  idleTimeoutMs?: number;
  onHandle?: (req: http.HttpRequest | null) => void;
}

export interface SpeechTranscriptionResult {
  ok: boolean;
  text: string;
  statusCode: number;
  protocol: SpeechWireProtocol;
  effectiveModel: string;
  usedFallback: boolean;
  errorMessage: string;
}

export interface WebSocketProbeOptions {
  endpoint: string;
  apiKey: string;
  model: string;
  languageTag?: string;
  usedCustomEndpoint?: boolean;
  allowCleartextHttp?: boolean;
  prompt?: string;
  customHeaders?: Record<string, string>;
  connectTimeoutMs?: number;
  idleTimeoutMs?: number;
  onCancelRegister?: (cancelFn: () => void) => void;
}

export interface TranscriptionProbeOptions {
  endpoint: string;
  apiKey: string;
  model: string;
  languageTag?: string;
  usedCustomEndpoint?: boolean;
  allowCleartextHttp?: boolean;
  prompt?: string;
  customHeaders?: Record<string, string>;
  connectTimeoutMs?: number;
  idleTimeoutMs?: number;
  onHandle?: (req: http.HttpRequest | null) => void;
  onCancelRegister?: (cancelFn: () => void) => void;
}

interface ParsedSpeechUrlParts {
  scheme: string;
  origin: string;
  host: string;
  port: string;
  path: string;
  query: string;
}

const DEFAULT_DASHSCOPE_QWEN_REALTIME_URL: string = 'wss://dashscope.aliyuncs.com/api-ws/v1/realtime';
const DEFAULT_DASHSCOPE_INFERENCE_URL: string = 'wss://dashscope.aliyuncs.com/api-ws/v1/inference';
const DEFAULT_OPENAI_REALTIME_URL: string = 'wss://api.openai.com/v1/realtime';

const EXPLICIT_STT_SUFFIXES: Array<string> = [
  '/audio/transcriptions',
  '/audio/translations',
  '/transcriptions',
  '/speech-to-text',
  '/stt'
];

const CHAT_LIKE_SUFFIXES: Array<string> = [
  '/chat/completions',
  '/responses',
  '/messages'
];

const SENSEVOICE_TAG_REGEX: RegExp = /<\|[^|>]{1,32}\|>/g;
const OPENAI_COMMIT_MIN_AUDIO_MS: number = 100;
const OPENAI_SILENCE_COMMIT_MS: number = 700;
const OPENAI_MIN_SPEECH_MS: number = 200;
const OPENAI_MIN_UNCOMMITTED_FOR_SILENCE_MS: number = 150;
const OPENAI_MAX_SPEECH_BUFFER_MS: number = 12000;
const OPENAI_MAX_SILENCE_BUFFER_MS: number = 15000;
const OPENAI_SPEECH_RMS_THRESHOLD: number = 0.007943;
const PRE_READY_BUFFER_SECONDS: number = 5;
const WAIT_READY_FINISH_TIMEOUT_MS: number = 3500;
const SESSION_UPDATE_FALLBACK_MS: number = 450;
const MAX_TRANSCRIPTION_WAV_BYTES: number = 4 * 1024 * 1024;
const MAX_TRANSCRIPTION_BODY_CHARS: number = 256 * 1024;
const MAX_MODEL_LEN: number = 160;
const MAX_PROMPT_LEN: number = 1024;

let cachedSystemSpeechStatus: SystemSpeechCapabilityStatus | null = null;

function isZhUi(): boolean {
  return AppStrings.currentLanguageCode() === 'zh';
}

function localizedText(zh: string, en: string): string {
  return isZhUi() ? zh : en;
}

function toWireProtocol(protocol: StreamingSpeechProtocol): SpeechWireProtocol {
  if (protocol === StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS) {
    return SpeechWireProtocol.DASHSCOPE_QWEN_REALTIME_WS;
  }
  if (protocol === StreamingSpeechProtocol.DASHSCOPE_INFERENCE_WS) {
    return SpeechWireProtocol.DASHSCOPE_INFERENCE_WS;
  }
  return SpeechWireProtocol.OPENAI_REALTIME_WS;
}

function parseSpeechUrlParts(rawUrl: string): ParsedSpeechUrlParts | null {
  const trimmed: string = rawUrl.trim();
  const schemeEnd: number = trimmed.indexOf('://');
  if (schemeEnd <= 0) {
    return null;
  }
  const scheme: string = trimmed.substring(0, schemeEnd).toLowerCase();
  const restStart: number = schemeEnd + 3;
  const slashIdx: number = trimmed.indexOf('/', restStart);
  const queryIdx: number = trimmed.indexOf('?', restStart);
  let authorityEnd: number = trimmed.length;
  if (slashIdx >= 0) {
    authorityEnd = Math.min(authorityEnd, slashIdx);
  }
  if (queryIdx >= 0) {
    authorityEnd = Math.min(authorityEnd, queryIdx);
  }
  const authority: string = trimmed.substring(restStart, authorityEnd);
  if (authority.length === 0 || authority.indexOf('@') >= 0) {
    return null;
  }

  let host: string = '';
  let port: string = '';
  if (authority.startsWith('[')) {
    const closeBracket: number = authority.indexOf(']');
    if (closeBracket <= 1) {
      return null;
    }
    host = authority.substring(0, closeBracket + 1).toLowerCase();
    const afterBracket: string = authority.substring(closeBracket + 1);
    if (afterBracket.startsWith(':')) {
      port = afterBracket.substring(1);
    }
  } else {
    const colonIdx: number = authority.indexOf(':');
    if (colonIdx >= 0) {
      host = authority.substring(0, colonIdx).toLowerCase();
      port = authority.substring(colonIdx + 1);
    } else {
      host = authority.toLowerCase();
    }
  }
  if (host.length === 0) {
    return null;
  }

  let path: string = '/';
  let query: string = '';
  if (authorityEnd < trimmed.length) {
    const tail: string = trimmed.substring(authorityEnd);
    const qPos: number = tail.indexOf('?');
    if (qPos >= 0) {
      const pathRaw: string = tail.substring(0, qPos);
      path = pathRaw.length > 0 ? pathRaw : '/';
      query = tail.substring(qPos + 1);
    } else {
      path = tail.length > 0 ? tail : '/';
    }
  }

  return {
    scheme: scheme,
    origin: `${scheme}://${authority}`,
    host: host,
    port: port,
    path: path,
    query: query
  };
}

function appendOrReplaceQueryParam(query: string, key: string, value: string): string {
  const encodedKey: string = encodeURIComponent(key);
  const encodedVal: string = encodeURIComponent(value);
  const pairs: Array<string> = query.length > 0 ? query.split('&') : [];
  let found: boolean = false;
  const kept: Array<string> = [];
  for (let i: number = 0; i < pairs.length; i++) {
    const item: string = pairs[i];
    if (item.length === 0) {
      continue;
    }
    const eqIdx: number = item.indexOf('=');
    const curKey: string = eqIdx >= 0 ? item.substring(0, eqIdx) : item;
    if (curKey.toLowerCase() === key.toLowerCase()) {
      found = true;
    }
    kept.push(item);
  }
  if (!found) {
    kept.push(`${encodedKey}=${encodedVal}`);
  }
  return kept.join('&');
}

function hasQueryParam(query: string, key: string): boolean {
  if (query.length === 0) {
    return false;
  }
  const pairs: Array<string> = query.split('&');
  for (let i: number = 0; i < pairs.length; i++) {
    const item: string = pairs[i];
    const eqIdx: number = item.indexOf('=');
    const curKey: string = (eqIdx >= 0 ? item.substring(0, eqIdx) : item).toLowerCase();
    if (curKey === key.toLowerCase()) {
      return true;
    }
  }
  return false;
}

function trimTrailingSlashes(path: string): string {
  let clean: string = path.trim();
  while (clean.length > 1 && clean.endsWith('/')) {
    clean = clean.substring(0, clean.length - 1);
  }
  return clean.length > 0 ? clean : '/';
}

function clampConnectTimeout(timeoutMs: number | undefined): number {
  const raw: number = timeoutMs !== undefined ? Math.floor(timeoutMs) : 10000;
  return Math.max(1000, Math.min(120000, raw));
}

function clampIdleTimeout(timeoutMs: number | undefined): number {
  const raw: number = timeoutMs !== undefined ? Math.floor(timeoutMs) : 30000;
  return Math.max(5000, Math.min(600000, raw));
}

function validateSpeechApiKey(apiKey: string, isLoopback: boolean): string {
  const trimmed: string = apiKey.trim();
  if (trimmed.length === 0) {
    if (!isLoopback) {
      throw new Error(AppStrings.get('copilot_voice_not_configured'));
    }
    return '';
  }
  for (let i: number = 0; i < trimmed.length; i++) {
    const code: number = trimmed.charCodeAt(i);
    if (code <= 0x20 || code === 0x7F) {
      throw new Error(AppStrings.get('ai_settings_key_invalid_chars'));
    }
  }
  return trimmed;
}

function sanitizeSpeechErrorMessage(
  raw: string,
  httpStatus: number = 0,
  apiKey: string = ''
): string {
  let text: string = raw.trim();
  const cleanKey: string = apiKey.trim();
  if (cleanKey.length >= 4) {
    text = text.split(cleanKey).join('***');
  }
  text = SafeLogRedactor.redactText(text).trim();
  if (text.length === 0) {
    return httpStatus > 0
      ? `HTTP ${httpStatus}`
      : localizedText('语音服务请求失败', 'Speech request failed.');
  }
  return text.length > 260 ? text.substring(0, 260) : text;
}

function extractSpeechJsonErrorText(root: Record<string, Object>): string {
  const errVal: Object | undefined = root['error'];
  if (typeof errVal === 'string' && errVal.trim().length > 0) {
    return errVal.trim();
  }
  const errRec: Record<string, Object> | null = JsonFieldReader.asRecord(errVal);
  if (errRec !== null) {
    const msg: string = JsonFieldReader.str(errRec, 'message').trim();
    if (msg.length > 0) {
      return msg;
    }
    const detail: string = JsonFieldReader.str(errRec, 'detail').trim();
    if (detail.length > 0) {
      return detail;
    }
    const errCode: string = JsonFieldReader.str(errRec, 'code').trim();
    if (errCode.length > 0) {
      return errCode;
    }
  }
  const message: string = JsonFieldReader.str(root, 'message').trim();
  if (message.length > 0) {
    return message;
  }
  const detail: string = JsonFieldReader.str(root, 'detail').trim();
  if (detail.length > 0) {
    return detail;
  }
  const code: string = JsonFieldReader.str(root, 'code').trim();
  return code;
}

function normalizeModelBasename(modelId: string): string {
  const clean: string = modelId.trim().toLowerCase();
  if (clean.length === 0) {
    return '';
  }
  const slashIdx: number = clean.lastIndexOf('/');
  const tail: string = slashIdx >= 0 ? clean.substring(slashIdx + 1).trim() : clean;
  return tail.length > 0 ? tail : clean;
}

function isDoubaoSeedAudioModel(norm: string): boolean {
  return norm.startsWith('doubao-seed-');
}

function openAiRealtimeDisallowsServerVad(modelId: string): boolean {
  const norm: string = normalizeModelBasename(modelId);
  return norm.includes('gpt-4o-mini-transcribe') ||
    norm.includes('gpt-live-transcribe') ||
    norm.includes('gpt-4o-transcribe');
}

function extractContentTextValue(contentVal: Object | undefined): string {
  if (typeof contentVal === 'string') {
    return contentVal;
  }
  const arr: Array<Object> = Array.isArray(contentVal) ? (contentVal as Array<Object>) : [];
  if (arr.length === 0) {
    return '';
  }
  const parts: Array<string> = [];
  for (let i: number = 0; i < arr.length; i++) {
    const item: Object = arr[i];
    if (typeof item === 'string') {
      const s: string = item.trim();
      if (s.length > 0) {
        parts.push(s);
      }
      continue;
    }
    const rec: Record<string, Object> | null = JsonFieldReader.asRecord(item);
    if (rec !== null) {
      let piece: string = JsonFieldReader.str(rec, 'text').trim();
      if (piece.length === 0) {
        piece = JsonFieldReader.str(rec, 'transcript').trim();
      }
      if (piece.length > 0) {
        parts.push(piece);
      }
    }
  }
  return parts.join(' ');
}

function resolveChatCompletionsEndpointUrl(
  endpointUrl: string,
  allowCleartextHttp: boolean
): string {
  if (!allowCleartextHttp) {
    return resolveSpeechChatCompletionsUrl(endpointUrl);
  }
  const trimmed: string = endpointUrl.trim();
  if (!isAllowedSpeechEndpointUri(trimmed, true)) {
    throw new Error('HTTPS, WSS, or HTTP speech endpoint without embedded credentials or fragment is required.');
  }
  const qIdx: number = trimmed.indexOf('?');
  const withoutQuery: string = qIdx >= 0 ? trimmed.substring(0, qIdx) : trimmed;
  const httpEquiv: string = toHttpEquivalentUriString(withoutQuery);
  const parts: ParsedSpeechUrlParts | null = parseSpeechUrlParts(httpEquiv);
  if (parts === null || !SafeAiHttpHelper.hasSafePath(parts.path)) {
    throw new Error('Invalid speech endpoint URL.');
  }
  let cleanPath: string = trimTrailingSlashes(parts.path);
  for (let i: number = 0; i < EXPLICIT_STT_SUFFIXES.length; i++) {
    const sfx: string = EXPLICIT_STT_SUFFIXES[i];
    if (cleanPath.toLowerCase().endsWith(sfx)) {
      cleanPath = trimTrailingSlashes(cleanPath.substring(0, cleanPath.length - sfx.length));
      break;
    }
  }
  if (cleanPath.toLowerCase().endsWith('/chat/completions')) {
    return `${parts.origin}${cleanPath}`;
  }
  if (cleanPath === '/') {
    return `${parts.origin}/v1/chat/completions`;
  }
  return `${parts.origin}${cleanPath}/chat/completions`;
}

function resolveDashScopeNativeEndpointUrl(
  endpointUrl: string,
  allowCleartextHttp: boolean
): string {
  if (!allowCleartextHttp) {
    return resolveDashScopeMultimodalGenerationUrl(endpointUrl);
  }
  const trimmed: string = endpointUrl.trim();
  if (!isAllowedSpeechEndpointUri(trimmed, true)) {
    throw new Error('Valid speech endpoint URL is required.');
  }
  const httpEquiv: string = toHttpEquivalentUriString(trimmed);
  const parts: ParsedSpeechUrlParts | null = parseSpeechUrlParts(httpEquiv);
  if (parts === null || !SafeAiHttpHelper.hasSafePath(parts.path)) {
    throw new Error('Invalid speech endpoint URL.');
  }
  return `${parts.origin}/api/v1/services/aigc/multimodal-generation/generation`;
}

function resolveMultipartTranscriptionsUrl(
  endpointUrl: string,
  allowCleartextHttp: boolean
): string {
  const trimmed: string = endpointUrl.trim();
  if (!isAllowedSpeechEndpointUri(trimmed, allowCleartextHttp)) {
    throw new Error('HTTPS, WSS, or loopback endpoint without embedded credentials or fragment is required.');
  }
  const httpEquiv: string = toHttpEquivalentUriString(trimmed);
  const parts: ParsedSpeechUrlParts | null = parseSpeechUrlParts(httpEquiv);
  if (parts === null || !SafeAiHttpHelper.hasSafePath(parts.path)) {
    throw new Error('Invalid speech endpoint URL.');
  }
  let cleanPath: string = trimTrailingSlashes(parts.path);
  const hostLower: string = parts.host;
  if (hostLower === 'bigmodel.cn' || hostLower.endsWith('.bigmodel.cn')) {
    if (cleanPath.toLowerCase().startsWith('/api/coding/paas')) {
      cleanPath = '/api/paas' + cleanPath.substring('/api/coding/paas'.length);
    } else if (cleanPath === '/') {
      cleanPath = '/api/paas/v4';
    }
  }
  const lowerClean: string = cleanPath.toLowerCase();
  for (let i: number = 0; i < EXPLICIT_STT_SUFFIXES.length; i++) {
    if (lowerClean.endsWith(EXPLICIT_STT_SUFFIXES[i])) {
      return `${parts.origin}${cleanPath}`;
    }
  }
  for (let i: number = 0; i < CHAT_LIKE_SUFFIXES.length; i++) {
    const sfx: string = CHAT_LIKE_SUFFIXES[i];
    if (lowerClean.endsWith(sfx)) {
      cleanPath = trimTrailingSlashes(cleanPath.substring(0, cleanPath.length - sfx.length));
      break;
    }
  }
  const finalPath: string = cleanPath === '/' ? '/v1/audio/transcriptions' : `${cleanPath}/audio/transcriptions`;
  return `${parts.origin}${finalPath}`;
}

export class StreamingSpeechPlanner {
  public static openAiRealtimeDisallowsServerVad(modelId: string): boolean {
    return openAiRealtimeDisallowsServerVad(modelId);
  }

  public static toWebSocketScheme(rawUrl: string): string {
    const trimmed: string = rawUrl.trim();
    const lower: string = trimmed.toLowerCase();
    if (lower.startsWith('https://')) {
      return `wss://${trimmed.substring(8)}`;
    }
    if (lower.startsWith('http://')) {
      return `ws://${trimmed.substring(7)}`;
    }
    return trimmed;
  }

  public static resolveStreamingSpeechEndpointUrl(
    protocol: StreamingSpeechProtocol,
    configuredUrl: string,
    model: string,
    allowCleartextHttp: boolean = false
  ): string {
    let fallbackDefault: string = DEFAULT_OPENAI_REALTIME_URL;
    if (protocol === StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS) {
      fallbackDefault = DEFAULT_DASHSCOPE_QWEN_REALTIME_URL;
    } else if (protocol === StreamingSpeechProtocol.DASHSCOPE_INFERENCE_WS) {
      fallbackDefault = DEFAULT_DASHSCOPE_INFERENCE_URL;
    }
    const trimmedInput: string = configuredUrl.trim();
    const rawInput: string = trimmedInput.length > 0 ? trimmedInput : fallbackDefault;
    if (!isAllowedSpeechEndpointUri(rawInput, allowCleartextHttp)) {
      throw new Error('HTTPS, WSS, or loopback endpoint without embedded credentials or fragment is required.');
    }

    const httpEquiv: string = toHttpEquivalentUriString(rawInput);
    const parts: ParsedSpeechUrlParts | null = parseSpeechUrlParts(httpEquiv);
    if (parts === null || !SafeAiHttpHelper.hasSafePath(parts.path)) {
      throw new Error('Invalid streaming speech endpoint URL.');
    }
    const isSecure: boolean = parts.scheme === 'https';
    const wsScheme: string = isSecure ? 'wss' : 'ws';
    const origPath: string = parts.path.length > 0 ? parts.path : '/';
    const lowerOrigPath: string = origPath.toLowerCase();

    let resolvedPath: string = origPath;
    let resolvedQuery: string = parts.query;

    if (protocol === StreamingSpeechProtocol.OPENAI_REALTIME_WS) {
      if (!lowerOrigPath.includes('/realtime')) {
        const basePath: string = trimTrailingSlashes(origPath);
        const lowerBase: string = basePath.toLowerCase();
        if (
          basePath === '/' ||
          basePath === '/v1' ||
          lowerBase.endsWith('/audio/transcriptions') ||
          lowerBase.endsWith('/chat/completions')
        ) {
          resolvedPath = '/v1/realtime';
        } else {
          resolvedPath = `${basePath}/realtime`;
        }
      }
      if (!hasQueryParam(resolvedQuery, 'intent')) {
        resolvedQuery = appendOrReplaceQueryParam(resolvedQuery, 'intent', 'transcription');
      }
    } else if (protocol === StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS) {
      if (!lowerOrigPath.includes('/realtime')) {
        resolvedPath = '/api-ws/v1/realtime';
      }
      const cleanModel: string = model.trim().slice(0, MAX_MODEL_LEN);
      const effectiveModel: string = cleanModel.length > 0 ? cleanModel : 'qwen3-asr-flash-realtime';
      if (!hasQueryParam(resolvedQuery, 'model')) {
        resolvedQuery = appendOrReplaceQueryParam(resolvedQuery, 'model', effectiveModel);
      }
    } else if (protocol === StreamingSpeechProtocol.DASHSCOPE_INFERENCE_WS) {
      if (!lowerOrigPath.includes('/api-ws/') && !lowerOrigPath.includes('/inference')) {
        resolvedPath = '/api-ws/v1/inference';
      }
    }

    const httpOriginNoScheme: string = parts.origin.substring(parts.scheme.length + 3);
    const querySuffix: string = resolvedQuery.length > 0 ? `?${resolvedQuery}` : '';
    return `${wsScheme}://${httpOriginNoScheme}${resolvedPath}${querySuffix}`;
  }

  public static plan(
    endpoint: string,
    model: string,
    usedCustomEndpoint: boolean = false,
    allowCleartextHttp: boolean = false
  ): StreamingSpeechPlan {
    const trimmed: string = endpoint.trim();
    if (!isAllowedSpeechEndpointUri(trimmed, allowCleartextHttp)) {
      throw new Error('HTTPS, WSS, or loopback endpoint without embedded credentials or fragment is required.');
    }
    const rawParts: ParsedSpeechUrlParts | null = parseSpeechUrlParts(trimmed);
    const httpEquiv: string = toHttpEquivalentUriString(trimmed);
    const httpParts: ParsedSpeechUrlParts | null = parseSpeechUrlParts(httpEquiv);
    if (rawParts === null || httpParts === null) {
      throw new Error('Invalid speech endpoint URL.');
    }

    const scheme: string = rawParts.scheme;
    const isWsScheme: boolean = scheme === 'ws' || scheme === 'wss';
    const hostLower: string = httpParts.host;
    const rawPath: string = httpParts.path.length > 0 ? httpParts.path : '/';
    const lowerPath: string = rawPath.toLowerCase();

    const isDashScope: boolean = AiModelCapabilitiesResolver.isDashScopeHost(hostLower);
    const isStandardDashScope: boolean = AiModelCapabilitiesResolver.isStandardDashScopeHost(hostLower);
    const isArk: boolean = AiModelCapabilitiesResolver.isVolcengineArkHost(hostLower);
    const isLoopback: boolean = AiModelCapabilitiesResolver.isLoopbackHost(hostLower);

    const trimmedModel: string = model.trim().slice(0, MAX_MODEL_LEN);
    const effectiveModel: string = trimmedModel.length > 0
      ? trimmedModel
      : VoiceSpeechSupport.inferDefaultSpeechModel(trimmed);
    const normModel: string = normalizeModelBasename(effectiveModel);
    const classification: SpeechModelClassification = VoiceSpeechSupport.classifySpeechModel(
      effectiveModel,
      hostLower
    );

    if (classification.kind === SpeechModelClass.TTS_ONLY) {
      return {
        protocol: SpeechWireProtocol.MULTIPART_TRANSCRIPTIONS,
        wsProtocol: null,
        isStreamingWs: false,
        resolvedUrl: trimmed,
        effectiveModel: effectiveModel,
        fallbackUrl: '',
        dedicatedAsr: false,
        unsupportedReason: AppStrings.get('speech_model_tts_unsupported'),
        allowCleartextHttp: allowCleartextHttp
      };
    }

    if (classification.kind === SpeechModelClass.ASYNC_FILETRANS) {
      return {
        protocol: SpeechWireProtocol.CHAT_COMPLETIONS_INPUT_AUDIO,
        wsProtocol: null,
        isStreamingWs: false,
        resolvedUrl: trimmed,
        effectiveModel: effectiveModel,
        fallbackUrl: '',
        dedicatedAsr: true,
        unsupportedReason: AppStrings.get('speech_model_async_filetrans_unsupported'),
        allowCleartextHttp: allowCleartextHttp
      };
    }

    const isQwenRealtimeModel: boolean = normModel.includes('qwen') &&
      normModel.includes('asr') &&
      (normModel.includes('-realtime') || normModel.includes('_realtime'));
    const isDashScopeInferenceModel: boolean = normModel.startsWith('paraformer') ||
      normModel.startsWith('fun-asr') ||
      normModel.startsWith('gummy') ||
      (normModel.includes('qwen') && normModel.includes('asr') && normModel.endsWith('-message'));

    if (isQwenRealtimeModel || lowerPath.includes('/api-ws/v1/realtime')) {
      const baseForWs: string = (usedCustomEndpoint || isStandardDashScope || isLoopback || !isDashScope)
        ? trimmed
        : DEFAULT_DASHSCOPE_QWEN_REALTIME_URL;
      const wsUrl: string = StreamingSpeechPlanner.resolveStreamingSpeechEndpointUrl(
        StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS,
        baseForWs,
        effectiveModel,
        allowCleartextHttp
      );
      return {
        protocol: SpeechWireProtocol.DASHSCOPE_QWEN_REALTIME_WS,
        wsProtocol: StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS,
        isStreamingWs: true,
        resolvedUrl: wsUrl,
        effectiveModel: effectiveModel,
        fallbackUrl: '',
        dedicatedAsr: true,
        unsupportedReason: '',
        allowCleartextHttp: allowCleartextHttp
      };
    }

    if (
      (isDashScope && isDashScopeInferenceModel && classification.kind === SpeechModelClass.REALTIME_STREAM) ||
      lowerPath.includes('/api-ws/v1/inference')
    ) {
      const baseForWs: string = (usedCustomEndpoint || isStandardDashScope || isLoopback || !isDashScope)
        ? trimmed
        : DEFAULT_DASHSCOPE_INFERENCE_URL;
      const wsUrl: string = StreamingSpeechPlanner.resolveStreamingSpeechEndpointUrl(
        StreamingSpeechProtocol.DASHSCOPE_INFERENCE_WS,
        baseForWs,
        effectiveModel,
        allowCleartextHttp
      );
      return {
        protocol: SpeechWireProtocol.DASHSCOPE_INFERENCE_WS,
        wsProtocol: StreamingSpeechProtocol.DASHSCOPE_INFERENCE_WS,
        isStreamingWs: true,
        resolvedUrl: wsUrl,
        effectiveModel: effectiveModel,
        fallbackUrl: '',
        dedicatedAsr: true,
        unsupportedReason: '',
        allowCleartextHttp: allowCleartextHttp
      };
    }

    if (
      (isWsScheme && lowerPath.includes('/realtime')) ||
      (!isDashScope && (normModel.includes('-realtime') || normModel.includes('_realtime') || normModel.includes('-live-transcribe')))
    ) {
      if (!isWsScheme && !isLoopback && !normModel.includes('gpt-') && !isDashScope) {
        return {
          protocol: SpeechWireProtocol.OPENAI_REALTIME_WS,
          wsProtocol: StreamingSpeechProtocol.OPENAI_REALTIME_WS,
          isStreamingWs: true,
          resolvedUrl: trimmed,
          effectiveModel: effectiveModel,
          fallbackUrl: '',
          dedicatedAsr: classification.dedicatedAsr,
          unsupportedReason: localizedText(
            `模型 ${effectiveModel} 需要对应的 WebSocket 实时流式端点，当前配置无法自动匹配`,
            `Model ${effectiveModel} requires a compatible WebSocket realtime streaming endpoint.`
          ),
          allowCleartextHttp: allowCleartextHttp
        };
      }
      const wsProto: StreamingSpeechProtocol = isDashScope
        ? StreamingSpeechProtocol.DASHSCOPE_INFERENCE_WS
        : StreamingSpeechProtocol.OPENAI_REALTIME_WS;
      const wsUrl: string = StreamingSpeechPlanner.resolveStreamingSpeechEndpointUrl(
        wsProto,
        trimmed,
        effectiveModel,
        allowCleartextHttp
      );
      return {
        protocol: toWireProtocol(wsProto),
        wsProtocol: wsProto,
        isStreamingWs: true,
        resolvedUrl: wsUrl,
        effectiveModel: effectiveModel,
        fallbackUrl: '',
        dedicatedAsr: classification.dedicatedAsr,
        unsupportedReason: '',
        allowCleartextHttp: allowCleartextHttp
      };
    }

    if (classification.kind === SpeechModelClass.REALTIME_STREAM) {
      return {
        protocol: SpeechWireProtocol.DASHSCOPE_QWEN_REALTIME_WS,
        wsProtocol: StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS,
        isStreamingWs: true,
        resolvedUrl: trimmed,
        effectiveModel: effectiveModel,
        fallbackUrl: '',
        dedicatedAsr: classification.dedicatedAsr,
        unsupportedReason: localizedText(
          `模型 ${effectiveModel} 仅支持实时流式协议，请检查端点地址`,
          `Model ${effectiveModel} requires a realtime streaming endpoint.`
        ),
        allowCleartextHttp: allowCleartextHttp
      };
    }

    if (isWsScheme) {
      let wsProto: StreamingSpeechProtocol = StreamingSpeechProtocol.OPENAI_REALTIME_WS;
      if (isDashScope && lowerPath.includes('/realtime')) {
        wsProto = StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS;
      } else if (isDashScope) {
        wsProto = StreamingSpeechProtocol.DASHSCOPE_INFERENCE_WS;
      }
      const wsUrl: string = StreamingSpeechPlanner.resolveStreamingSpeechEndpointUrl(
        wsProto,
        trimmed,
        effectiveModel,
        allowCleartextHttp
      );
      return {
        protocol: toWireProtocol(wsProto),
        wsProtocol: wsProto,
        isStreamingWs: true,
        resolvedUrl: wsUrl,
        effectiveModel: effectiveModel,
        fallbackUrl: '',
        dedicatedAsr: classification.dedicatedAsr,
        unsupportedReason: '',
        allowCleartextHttp: allowCleartextHttp
      };
    }

    if (lowerPath.includes('/multimodal-generation/generation')) {
      const nativeUrl: string = resolveDashScopeNativeEndpointUrl(trimmed, allowCleartextHttp);
      return {
        protocol: SpeechWireProtocol.DASHSCOPE_MULTIMODAL_GENERATION,
        wsProtocol: null,
        isStreamingWs: false,
        resolvedUrl: nativeUrl,
        effectiveModel: effectiveModel,
        fallbackUrl: '',
        dedicatedAsr: true,
        unsupportedReason: '',
        allowCleartextHttp: allowCleartextHttp
      };
    }

    const cleanPathNoTrailing: string = trimTrailingSlashes(lowerPath);
    for (let i: number = 0; i < EXPLICIT_STT_SUFFIXES.length; i++) {
      if (cleanPathNoTrailing.endsWith(EXPLICIT_STT_SUFFIXES[i])) {
        const sttUrl: string = resolveMultipartTranscriptionsUrl(trimmed, allowCleartextHttp);
        return {
          protocol: SpeechWireProtocol.MULTIPART_TRANSCRIPTIONS,
          wsProtocol: null,
          isStreamingWs: false,
          resolvedUrl: sttUrl,
          effectiveModel: effectiveModel,
          fallbackUrl: '',
          dedicatedAsr: classification.dedicatedAsr,
          unsupportedReason: '',
          allowCleartextHttp: allowCleartextHttp
        };
      }
    }

    const explicitChatPath: boolean = cleanPathNoTrailing.endsWith('/chat/completions');
    const useChatInputAudio: boolean = explicitChatPath ||
      classification.kind === SpeechModelClass.SYNC_CHAT_INPUT_AUDIO ||
      classification.kind === SpeechModelClass.AUDIO_UNDERSTANDING ||
      (isArk && classification.kind !== SpeechModelClass.SYNC_MULTIPART);

    if (useChatInputAudio) {
      const chatUrl: string = resolveChatCompletionsEndpointUrl(trimmed, allowCleartextHttp);
      const fallbackUrl: string = (
        classification.dedicatedAsr && (isDashScope || lowerPath.includes('/compatible-mode/'))
      )
        ? resolveDashScopeNativeEndpointUrl(trimmed, allowCleartextHttp)
        : '';
      return {
        protocol: SpeechWireProtocol.CHAT_COMPLETIONS_INPUT_AUDIO,
        wsProtocol: null,
        isStreamingWs: false,
        resolvedUrl: chatUrl,
        effectiveModel: effectiveModel,
        fallbackUrl: fallbackUrl,
        dedicatedAsr: classification.dedicatedAsr,
        unsupportedReason: '',
        allowCleartextHttp: allowCleartextHttp
      };
    }

    const multipartUrl: string = resolveMultipartTranscriptionsUrl(trimmed, allowCleartextHttp);
    return {
      protocol: SpeechWireProtocol.MULTIPART_TRANSCRIPTIONS,
      wsProtocol: null,
      isStreamingWs: false,
      resolvedUrl: multipartUrl,
      effectiveModel: effectiveModel,
      fallbackUrl: '',
      dedicatedAsr: classification.dedicatedAsr,
      unsupportedReason: '',
      allowCleartextHttp: allowCleartextHttp
    };
  }

  public static resolve(
    endpoint: string,
    model: string,
    usedCustomEndpoint: boolean = false,
    allowCleartextHttp: boolean = false
  ): StreamingSpeechPlan {
    return StreamingSpeechPlanner.plan(endpoint, model, usedCustomEndpoint, allowCleartextHttp);
  }
}

export class StreamingSpeechSession {
  private readonly config: StreamingSpeechConfig;
  private readonly callbacks: StreamingSpeechCallbacks;
  private readonly taskId: string = util.generateRandomUUID(true);
  private readonly base64Helper: util.Base64Helper = new util.Base64Helper();

  private readonly preReadyQueue: Array<Uint8Array> = [];
  private readonly partialByItemId: Map<string, string> = new Map<string, string>();

  private activeWs: webSocket.WebSocket | null = null;
  private connectTimerId: number = -1;
  private finishTimerId: number = -1;
  private sessionUpdateFallbackTimerId: number = -1;

  private started: boolean = false;
  private ready: boolean = false;
  private finishRequested: boolean = false;
  private finishSent: boolean = false;
  private aborted: boolean = false;
  private terminalNotified: boolean = false;
  private sessionUpdateSent: boolean = false;

  private hasUncommittedAudio: boolean = false;
  private uncommittedAudioMs: number = 0;
  private speechDetectedSinceCommit: boolean = false;
  private speechAudioMs: number = 0;
  private trailingSilenceMs: number = 0;
  private pendingCommits: number = 0;
  private inferenceSegmentSeq: number = 0;
  private preReadyBufferedBytes: number = 0;

  constructor(config: StreamingSpeechConfig, callbacks: StreamingSpeechCallbacks) {
    this.config = config;
    this.callbacks = callbacks;
  }

  public getRequiredSampleRate(): number {
    if (this.config.protocol === StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS) {
      return 16000;
    }
    if (this.config.protocol === StreamingSpeechProtocol.DASHSCOPE_INFERENCE_WS) {
      return this.config.model.toLowerCase().includes('8k') ? 8000 : 16000;
    }
    return 24000;
  }

  public static resampleMonoPcm16(
    samples: Int16Array,
    count: number,
    fromRate: number,
    toRate: number
  ): Int16Array {
    const n: number = Math.min(count, samples.length);
    if (n <= 0 || fromRate <= 0 || toRate <= 0) {
      return new Int16Array(0);
    }
    if (fromRate === toRate) {
      return samples.slice(0, n);
    }
    const outLen: number = Math.max(1, Math.round((n * toRate) / fromRate));
    const out: Int16Array = new Int16Array(outLen);
    for (let i: number = 0; i < outLen; i++) {
      const pos: number = (i * fromRate) / toRate;
      const idx0: number = Math.min(Math.floor(pos), n - 1);
      const idx1: number = Math.min(idx0 + 1, n - 1);
      const frac: number = pos - idx0;
      const v: number = samples[idx0] * (1 - frac) + samples[idx1] * frac;
      out[i] = Math.max(-32768, Math.min(32767, Math.round(v)));
    }
    return out;
  }

  public static pcm16ToLeBytes(samples: Int16Array): Uint8Array {
    const out: Uint8Array = new Uint8Array(samples.length * 2);
    for (let i: number = 0; i < samples.length; i++) {
      const v: number = samples[i] & 0xFFFF;
      out[i * 2] = v & 0xFF;
      out[i * 2 + 1] = (v >>> 8) & 0xFF;
    }
    return out;
  }

  public static computeLePcm16Rms(pcmBytes: Uint8Array): number {
    const sampleCount: number = Math.floor(pcmBytes.length / 2);
    if (sampleCount <= 0) {
      return 0;
    }
    let sumSq: number = 0;
    for (let i: number = 0; i < sampleCount; i++) {
      const lo: number = pcmBytes[i * 2] & 0xFF;
      const hi: number = pcmBytes[i * 2 + 1] & 0xFF;
      let val: number = lo | (hi << 8);
      if ((val & 0x8000) !== 0) {
        val -= 0x10000;
      }
      const norm: number = val / 32768.0;
      sumSq += norm * norm;
    }
    return Math.sqrt(sumSq / sampleCount);
  }

  public start(): void {
    if (this.started || this.aborted || this.terminalNotified) {
      return;
    }
    this.started = true;

    const allowCleartext: boolean = this.config.allowCleartextHttp === true;
    let resolvedUrl: string = '';
    const headers: Record<string, string> = {};
    try {
      resolvedUrl = StreamingSpeechPlanner.resolveStreamingSpeechEndpointUrl(
        this.config.protocol,
        this.config.endpointUrl,
        this.config.model,
        allowCleartext
      );
      const httpEquiv: string = toHttpEquivalentUriString(resolvedUrl);
      const parts: ParsedSpeechUrlParts | null = parseSpeechUrlParts(httpEquiv);
      if (parts === null) {
        throw new Error('Invalid WebSocket speech URL.');
      }
      const isLoopback: boolean = AiModelCapabilitiesResolver.isLoopbackHost(parts.host);
      const cleanKey: string = validateSpeechApiKey(this.config.apiKey, isLoopback);
      const flags: AppliedCustomHeaderFlags = AiModelCapabilitiesResolver.applyValidatedCustomHeaders(
        headers,
        this.config.customHeaders
      );
      if (!flags.hasAuthorization && cleanKey.length > 0) {
        headers['Authorization'] = `Bearer ${cleanKey}`;
      }
    } catch (err) {
      const rawErr: string = err instanceof Error ? err.message : 'Invalid streaming speech configuration.';
      this.fail(sanitizeSpeechErrorMessage(rawErr, 0, this.config.apiKey));
      return;
    }

    const ws: webSocket.WebSocket = webSocket.createWebSocket();
    this.activeWs = ws;

    ws.on('open', (err: BusinessError, _value: Object) => {
      if (!this.acceptCallback(ws)) {
        return;
      }
      if (err !== undefined && err !== null && err.code !== 0) {
        this.fail(sanitizeSpeechErrorMessage(err.message || 'WebSocket open failed.', err.code, this.config.apiKey));
        return;
      }
      this.clearConnectTimer();
      if (this.config.protocol === StreamingSpeechProtocol.DASHSCOPE_INFERENCE_WS) {
        this.sendInferenceRunTask(ws);
      }
    });

    ws.on('message', (err: BusinessError, value: string | ArrayBuffer) => {
      if (!this.acceptCallback(ws)) {
        return;
      }
      if (err !== undefined && err !== null && err.code !== 0) {
        return;
      }
      if (typeof value === 'string') {
        this.handleTextMessage(ws, value);
      }
    });

    ws.on('close', (_err: BusinessError, closeResult: webSocket.CloseResult) => {
      if (!this.acceptCallback(ws)) {
        return;
      }
      const code: number = closeResult !== undefined && closeResult !== null ? closeResult.code : 1006;
      const reason: string = closeResult !== undefined && closeResult !== null ? closeResult.reason.trim() : '';
      if (this.ready && (this.finishSent || this.finishRequested || code === 1000)) {
        this.finishCleanly(ws);
      } else if (!this.ready) {
        const detail: string = reason.length > 0
          ? reason
          : localizedText(`语音连接在就绪前已关闭 (${code})`, `WebSocket closed before speech session became ready (${code}).`);
        this.fail(sanitizeSpeechErrorMessage(detail, 0, this.config.apiKey));
      } else {
        const detail: string = reason.length > 0
          ? reason
          : localizedText(`语音连接意外断开 (${code})`, `WebSocket closed unexpectedly (${code}).`);
        this.fail(sanitizeSpeechErrorMessage(detail, 0, this.config.apiKey));
      }
    });

    ws.on('error', (err: BusinessError) => {
      if (!this.acceptCallback(ws)) {
        return;
      }
      const errCode: number = err !== undefined && err !== null ? err.code : 0;
      const errMsg: string = err !== undefined && err !== null && err.message.length > 0
        ? err.message
        : 'WebSocket connection failed.';
      this.fail(sanitizeSpeechErrorMessage(errMsg, errCode, this.config.apiKey));
    });

    const connectTimeoutMs: number = clampConnectTimeout(this.config.connectTimeoutMs);
    const idleTimeoutMs: number = clampIdleTimeout(this.config.idleTimeoutMs);
    const connectOpts: webSocket.WebSocketRequestOptions = {
      header: headers,
      proxy: 'no-proxy'
    };
    if (deviceInfo.sdkApiVersion >= 21) {
      connectOpts.pingInterval = Math.max(5, Math.min(60, Math.round(idleTimeoutMs / 1000)));
      connectOpts.pongTimeout = 10;
    }
    if (deviceInfo.sdkApiVersion >= 26) {
      connectOpts.minSupportTlsProtocol = webSocket.TlsProtocol.TLS_V_1_2;
    }

    this.armConnectTimer(connectTimeoutMs);
    ws.connect(resolvedUrl, connectOpts).catch((err: BusinessError) => {
      if (!this.acceptCallback(ws)) {
        return;
      }
      const errCode: number = err !== undefined && err !== null ? err.code : 0;
      const errMsg: string = err !== undefined && err !== null && err.message.length > 0
        ? err.message
        : 'Failed to open streaming speech connection.';
      this.fail(sanitizeSpeechErrorMessage(errMsg, errCode, this.config.apiKey));
    });
  }

  public pushPcm16(samples: Int16Array, count: number = samples.length, sourceSampleRate: number = 16000): void {
    if (count <= 0 || sourceSampleRate <= 0 || this.aborted || this.terminalNotified || this.finishRequested) {
      return;
    }
    const targetRate: number = this.getRequiredSampleRate();
    const resampled: Int16Array = StreamingSpeechSession.resampleMonoPcm16(
      samples,
      count,
      sourceSampleRate,
      targetRate
    );
    if (resampled.length === 0) {
      return;
    }
    const leBytes: Uint8Array = StreamingSpeechSession.pcm16ToLeBytes(resampled);
    this.enqueueOrDispatchBytes(leBytes, targetRate);
  }

  public pushPcm16Bytes(pcmBytes: Uint8Array, sourceSampleRate: number = 16000): void {
    if (pcmBytes.byteLength < 2 || sourceSampleRate <= 0 || this.aborted || this.terminalNotified || this.finishRequested) {
      return;
    }
    const sampleCount: number = Math.floor(pcmBytes.byteLength / 2);
    const targetRate: number = this.getRequiredSampleRate();
    if (sourceSampleRate === targetRate && pcmBytes.byteLength % 2 === 0) {
      this.enqueueOrDispatchBytes(new Uint8Array(pcmBytes), targetRate);
      return;
    }
    const samples: Int16Array = new Int16Array(sampleCount);
    for (let i: number = 0; i < sampleCount; i++) {
      const lo: number = pcmBytes[i * 2] & 0xFF;
      const hi: number = pcmBytes[i * 2 + 1] & 0xFF;
      let val: number = lo | (hi << 8);
      if ((val & 0x8000) !== 0) {
        val -= 0x10000;
      }
      samples[i] = val;
    }
    this.pushPcm16(samples, sampleCount, sourceSampleRate);
  }

  public finish(): void {
    if (this.aborted || this.terminalNotified || this.finishRequested) {
      return;
    }
    this.finishRequested = true;
    if (this.ready) {
      if (this.activeWs !== null) {
        this.beginFinish(this.activeWs);
      }
    } else if (this.started) {
      this.armFinishTimer(WAIT_READY_FINISH_TIMEOUT_MS, () => {
        if (!this.aborted && !this.terminalNotified && !this.ready) {
          this.fail(
            localizedText(
              '语音连接在会话就绪前已超时或关闭',
              'WebSocket connection closed or timed out before speech session became ready.'
            )
          );
        }
      });
    }
  }

  public abort(): void {
    this.close();
  }

  public close(): void {
    if (this.aborted) {
      return;
    }
    this.aborted = true;
    this.terminalNotified = true;
    this.preReadyQueue.length = 0;
    this.preReadyBufferedBytes = 0;
    this.partialByItemId.clear();
    this.clearAllTimers();
    this.detachAndCloseSocket(this.activeWs, 'client_abort');
    this.activeWs = null;
  }

  private enqueueOrDispatchBytes(leBytes: Uint8Array, targetRate: number): void {
    if (!this.ready) {
      const maxQueueBytes: number = targetRate * 2 * PRE_READY_BUFFER_SECONDS;
      while (this.preReadyBufferedBytes + leBytes.byteLength > maxQueueBytes && this.preReadyQueue.length > 0) {
        const dropped: Uint8Array | undefined = this.preReadyQueue.shift();
        if (dropped !== undefined) {
          this.preReadyBufferedBytes -= dropped.byteLength;
        }
      }
      this.preReadyQueue.push(leBytes);
      this.preReadyBufferedBytes += leBytes.byteLength;
      return;
    }
    if (this.activeWs !== null) {
      this.dispatchAudioChunk(this.activeWs, leBytes);
    }
  }

  private acceptCallback(ws: webSocket.WebSocket): boolean {
    if (this.aborted || this.terminalNotified) {
      return false;
    }
    if (this.activeWs === null) {
      this.activeWs = ws;
      return true;
    }
    return this.activeWs === ws;
  }

  private markReady(ws: webSocket.WebSocket): void {
    if (this.ready || this.aborted || this.terminalNotified) {
      return;
    }
    this.ready = true;
    this.clearConnectTimer();
    this.clearFinishTimer();
    this.clearSessionUpdateFallbackTimer();
    if (this.callbacks.onReady !== undefined) {
      try {
        this.callbacks.onReady();
      } catch (_) {
      }
    }
    while (this.preReadyQueue.length > 0 && !this.aborted && !this.terminalNotified) {
      const chunk: Uint8Array | undefined = this.preReadyQueue.shift();
      if (chunk === undefined) {
        continue;
      }
      this.preReadyBufferedBytes -= chunk.byteLength;
      this.dispatchAudioChunk(ws, chunk);
    }
    this.preReadyBufferedBytes = 0;
    if (this.finishRequested && !this.finishSent && !this.aborted && !this.terminalNotified) {
      this.beginFinish(ws);
    }
  }

  private beginFinish(ws: webSocket.WebSocket): void {
    if (this.aborted || this.terminalNotified || this.finishSent) {
      return;
    }
    this.finishSent = true;
    let timeoutMs: number = 4000;
    if (
      this.config.protocol === StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS ||
      this.config.protocol === StreamingSpeechProtocol.DASHSCOPE_INFERENCE_WS
    ) {
      timeoutMs = 4500;
    }
    this.armFinishTimer(timeoutMs, () => {
      if (!this.aborted && !this.terminalNotified) {
        this.finishCleanly(this.activeWs);
      }
    });

    if (this.config.protocol === StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS) {
      if (this.config.enableServerVad !== true && this.hasUncommittedAudio) {
        const commitMsg: Record<string, Object> = {};
        commitMsg['type'] = 'input_audio_buffer.commit';
        this.sendJsonSafe(ws, commitMsg);
        this.hasUncommittedAudio = false;
      }
      const finishMsg: Record<string, Object> = {};
      finishMsg['type'] = 'session.finish';
      this.sendJsonSafe(ws, finishMsg);
      return;
    }

    if (this.config.protocol === StreamingSpeechProtocol.DASHSCOPE_INFERENCE_WS) {
      const header: Record<string, Object> = {};
      header['action'] = 'finish-task';
      header['task_id'] = this.taskId;
      header['streaming'] = 'duplex';
      const emptyInput: Record<string, Object> = {};
      const payload: Record<string, Object> = {};
      payload['input'] = emptyInput;
      const root: Record<string, Object> = {};
      root['header'] = header;
      root['payload'] = payload;
      this.sendJsonSafe(ws, root);
      return;
    }

    if (this.hasUncommittedAudio && this.uncommittedAudioMs >= OPENAI_COMMIT_MIN_AUDIO_MS) {
      this.sendOpenAiCommit(ws);
    } else if (this.pendingCommits === 0) {
      this.finishCleanly(ws);
    }
  }

  private dispatchAudioChunk(ws: webSocket.WebSocket, pcmBytes: Uint8Array): void {
    if (pcmBytes.byteLength === 0) {
      return;
    }
    if (this.config.protocol === StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS) {
      this.hasUncommittedAudio = true;
      const msg: Record<string, Object> = {};
      msg['type'] = 'input_audio_buffer.append';
      msg['audio'] = this.base64Helper.encodeToStringSync(pcmBytes);
      this.sendJsonSafe(ws, msg);
      return;
    }

    if (this.config.protocol === StreamingSpeechProtocol.DASHSCOPE_INFERENCE_WS) {
      const ab: ArrayBuffer = pcmBytes.buffer.slice(
        pcmBytes.byteOffset,
        pcmBytes.byteOffset + pcmBytes.byteLength
      );
      ws.send(ab).catch(() => {});
      return;
    }

    this.hasUncommittedAudio = true;
    const chunkSamples: number = Math.floor(pcmBytes.byteLength / 2);
    const chunkMs: number = Math.max(1, Math.floor((chunkSamples * 1000 + 12000) / 24000));
    this.uncommittedAudioMs += chunkMs;

    const appendMsg: Record<string, Object> = {};
    appendMsg['type'] = 'input_audio_buffer.append';
    appendMsg['audio'] = this.base64Helper.encodeToStringSync(pcmBytes);
    this.sendJsonSafe(ws, appendMsg);

    const serverVadActive: boolean = this.config.enableServerVad !== false &&
      !openAiRealtimeDisallowsServerVad(this.config.model);
    if (!serverVadActive) {
      const rms: number = StreamingSpeechSession.computeLePcm16Rms(pcmBytes);
      if (rms >= OPENAI_SPEECH_RMS_THRESHOLD) {
        this.speechDetectedSinceCommit = true;
        this.speechAudioMs += chunkMs;
        this.trailingSilenceMs = 0;
      } else if (this.speechDetectedSinceCommit) {
        this.trailingSilenceMs += chunkMs;
      }

      if (
        this.speechDetectedSinceCommit &&
        this.speechAudioMs >= OPENAI_MIN_SPEECH_MS &&
        this.uncommittedAudioMs >= OPENAI_MIN_UNCOMMITTED_FOR_SILENCE_MS &&
        this.trailingSilenceMs >= OPENAI_SILENCE_COMMIT_MS
      ) {
        this.sendOpenAiCommit(ws);
      } else if (this.speechDetectedSinceCommit && this.uncommittedAudioMs >= OPENAI_MAX_SPEECH_BUFFER_MS) {
        this.sendOpenAiCommit(ws);
      } else if (!this.speechDetectedSinceCommit && this.uncommittedAudioMs >= OPENAI_MAX_SILENCE_BUFFER_MS) {
        const clearMsg: Record<string, Object> = {};
        clearMsg['type'] = 'input_audio_buffer.clear';
        this.sendJsonSafe(ws, clearMsg);
        this.hasUncommittedAudio = false;
        this.uncommittedAudioMs = 0;
        this.speechAudioMs = 0;
        this.trailingSilenceMs = 0;
      }
    }
  }

  private sendOpenAiCommit(ws: webSocket.WebSocket): void {
    const commitMsg: Record<string, Object> = {};
    commitMsg['type'] = 'input_audio_buffer.commit';
    this.sendJsonSafe(ws, commitMsg);
    this.hasUncommittedAudio = false;
    this.speechDetectedSinceCommit = false;
    this.uncommittedAudioMs = 0;
    this.speechAudioMs = 0;
    this.trailingSilenceMs = 0;
    this.pendingCommits += 1;
  }

  private sendInferenceRunTask(ws: webSocket.WebSocket): void {
    const cleanModel: string = this.config.model.trim();
    const effectiveModel: string = cleanModel.length > 0 ? cleanModel : 'paraformer-realtime-v2';
    const lowerModel: string = effectiveModel.toLowerCase();
    const isLegacyV1: boolean = lowerModel.endsWith('-v1') || lowerModel === 'paraformer-realtime-v1';
    const is8k: boolean = lowerModel.includes('8k');
    const cleanLang: string = VoiceSpeechSupport.normalizeSpeechLanguage(this.config.language ?? '');

    const params: Record<string, Object> = {};
    params['format'] = 'pcm';
    params['sample_rate'] = this.getRequiredSampleRate();
    if (!isLegacyV1) {
      params['heartbeat'] = true;
      if (cleanLang.length > 0 && !is8k) {
        const hints: Array<string> = [cleanLang];
        params['language_hints'] = hints;
      }
    }

    const header: Record<string, Object> = {};
    header['action'] = 'run-task';
    header['task_id'] = this.taskId;
    header['streaming'] = 'duplex';

    const emptyInput: Record<string, Object> = {};
    const payload: Record<string, Object> = {};
    payload['task_group'] = 'audio';
    payload['task'] = 'asr';
    payload['function'] = 'recognition';
    payload['model'] = effectiveModel;
    payload['parameters'] = params;
    payload['input'] = emptyInput;

    const root: Record<string, Object> = {};
    root['header'] = header;
    root['payload'] = payload;
    this.sendJsonSafe(ws, root);
  }

  private sendRealtimeSessionUpdate(ws: webSocket.WebSocket): void {
    if (this.sessionUpdateSent) {
      return;
    }
    this.sessionUpdateSent = true;
    const cleanLang: string = VoiceSpeechSupport.normalizeSpeechLanguage(this.config.language ?? '');

    if (this.config.protocol === StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS) {
      const trObj: Record<string, Object> = {};
      if (cleanLang.length > 0) {
        trObj['language'] = cleanLang;
      }
      const sessionObj: Record<string, Object | null> = {};
      sessionObj['modalities'] = ['text'];
      sessionObj['input_audio_format'] = 'pcm';
      sessionObj['sample_rate'] = 16000;
      sessionObj['input_audio_transcription'] = trObj;
      if (this.config.enableServerVad === true) {
        const vadObj: Record<string, Object> = {};
        vadObj['type'] = 'server_vad';
        vadObj['threshold'] = 0.2;
        vadObj['silence_duration_ms'] = 500;
        sessionObj['turn_detection'] = vadObj;
      } else {
        sessionObj['turn_detection'] = null;
      }
      const root: Record<string, Object> = {};
      root['event_id'] = `evt_${util.generateRandomUUID(true).replace(/-/g, '').slice(0, 16)}`;
      root['type'] = 'session.update';
      root['session'] = sessionObj;
      this.sendJsonSafe(ws, root);
      return;
    }

    const cleanModel: string = this.config.model.trim();
    const effectiveModel: string = cleanModel.length > 0 ? cleanModel : 'gpt-live-transcribe';
    const useServerVad: boolean = this.config.enableServerVad !== false &&
      !openAiRealtimeDisallowsServerVad(effectiveModel);

    const trObj: Record<string, Object> = {};
    trObj['model'] = effectiveModel;
    if (cleanLang.length > 0) {
      trObj['language'] = cleanLang;
    }
    const cleanPrompt: string = (this.config.prompt ?? '').trim().slice(0, MAX_PROMPT_LEN);
    if (cleanPrompt.length > 0) {
      trObj['prompt'] = cleanPrompt;
    }

    const formatObj: Record<string, Object> = {};
    formatObj['type'] = 'audio/pcm';
    formatObj['rate'] = this.getRequiredSampleRate();

    const nrObj: Record<string, Object> = {};
    nrObj['type'] = 'near_field';

    const inputObj: Record<string, Object | null> = {};
    inputObj['format'] = formatObj;
    inputObj['noise_reduction'] = nrObj;
    inputObj['transcription'] = trObj;
    if (useServerVad) {
      const vadObj: Record<string, Object> = {};
      vadObj['type'] = 'server_vad';
      vadObj['threshold'] = 0.5;
      vadObj['prefix_padding_ms'] = 300;
      vadObj['silence_duration_ms'] = 500;
      inputObj['turn_detection'] = vadObj;
    } else {
      inputObj['turn_detection'] = null;
    }

    const audioObj: Record<string, Object> = {};
    audioObj['input'] = inputObj;

    const sessionObj: Record<string, Object> = {};
    sessionObj['type'] = 'transcription';
    sessionObj['audio'] = audioObj;

    const root: Record<string, Object> = {};
    root['type'] = 'session.update';
    root['session'] = sessionObj;
    this.sendJsonSafe(ws, root);
  }

  private handleTextMessage(ws: webSocket.WebSocket, text: string): void {
    const root: Record<string, Object> | null = JsonFieldReader.parseRecord(text);
    if (root === null) {
      return;
    }
    if (this.config.protocol === StreamingSpeechProtocol.DASHSCOPE_INFERENCE_WS) {
      this.handleInferenceMessage(ws, root);
      return;
    }

    const type: string = JsonFieldReader.str(root, 'type').trim();
    if (type === 'session.created' || type === 'transcription_session.created') {
      this.sendRealtimeSessionUpdate(ws);
      if (this.config.protocol === StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS) {
        this.clearSessionUpdateFallbackTimer();
        this.sessionUpdateFallbackTimerId = setTimeout(() => {
          this.sessionUpdateFallbackTimerId = -1;
          if (!this.aborted && !this.terminalNotified && !this.ready && this.activeWs === ws) {
            this.markReady(ws);
          }
        }, SESSION_UPDATE_FALLBACK_MS);
      }
      return;
    }

    if (type === 'session.updated' || type === 'transcription_session.updated') {
      this.markReady(ws);
      return;
    }

    if (type === 'input_audio_buffer.committed') {
      if (this.config.enableServerVad === true) {
        this.hasUncommittedAudio = false;
        this.uncommittedAudioMs = 0;
      }
      return;
    }

    if (type === 'conversation.item.input_audio_transcription.delta') {
      const rawItemId: string = JsonFieldReader.str(root, 'item_id').trim();
      const itemId: string = rawItemId.length > 0 ? rawItemId : 'oai-cur';
      const delta: string = JsonFieldReader.str(root, 'delta');
      const prev: string = this.partialByItemId.get(itemId) ?? '';
      const combined: string = prev + delta;
      this.partialByItemId.set(itemId, combined);
      const clean: string = VoiceSpeechSupport.sanitizeRecognizedText(combined);
      if (clean.length > 0) {
        this.emitResult({ segmentId: itemId, text: clean, isFinal: false });
      }
      return;
    }

    if (type === 'conversation.item.input_audio_transcription.text') {
      const rawItemId: string = JsonFieldReader.str(root, 'item_id').trim();
      const itemId: string = rawItemId.length > 0 ? rawItemId : 'qwen-cur';
      const combined: string = JsonFieldReader.str(root, 'text') + JsonFieldReader.str(root, 'stash');
      const clean: string = VoiceSpeechSupport.sanitizeRecognizedText(combined);
      if (clean.length > 0) {
        this.emitResult({ segmentId: itemId, text: clean, isFinal: false });
      }
      return;
    }

    if (type === 'conversation.item.input_audio_transcription.completed') {
      if (this.pendingCommits > 0) {
        this.pendingCommits -= 1;
      }
      if (this.config.enableServerVad === true) {
        this.hasUncommittedAudio = false;
        this.uncommittedAudioMs = 0;
      }
      const rawItemId: string = JsonFieldReader.str(root, 'item_id').trim();
      const itemId: string = rawItemId.length > 0 ? rawItemId : 'oai-cur';
      const acc: string = this.partialByItemId.get(itemId) ?? '';
      this.partialByItemId.delete(itemId);
      const rawTranscript: string = JsonFieldReader.str(root, 'transcript').trim().length > 0
        ? JsonFieldReader.str(root, 'transcript')
        : acc;
      const clean: string = VoiceSpeechSupport.sanitizeRecognizedText(rawTranscript);
      if (clean.length > 0) {
        this.emitResult({ segmentId: itemId, text: clean, isFinal: true });
      }
      if (
        this.finishSent &&
        this.config.protocol !== StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS &&
        this.pendingCommits === 0
      ) {
        this.finishCleanly(ws);
      }
      return;
    }

    if (type === 'conversation.item.input_audio_transcription.failed') {
      if (this.pendingCommits > 0) {
        this.pendingCommits -= 1;
      }
      const errObj: Record<string, Object> | null = JsonFieldReader.obj(root, 'error');
      const code: string = errObj !== null ? JsonFieldReader.str(errObj, 'code').trim() : '';
      const detail: string = extractSpeechJsonErrorText(root);
      if (this.finishSent && this.isCommitEmptyError(code, detail)) {
        if (
          this.config.protocol === StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS ||
          this.pendingCommits === 0
        ) {
          this.finishCleanly(ws);
        }
        return;
      }
      const msg: string = detail.trim().length > 0 ? detail : 'Realtime transcription failed.';
      this.fail(sanitizeSpeechErrorMessage(msg, 0, this.config.apiKey));
      return;
    }

    if (type === 'session.finished') {
      this.finishCleanly(ws);
      return;
    }

    if (type === 'error') {
      const errObj: Record<string, Object> | null = JsonFieldReader.obj(root, 'error');
      const code: string = errObj !== null ? JsonFieldReader.str(errObj, 'code').trim() : '';
      const detail: string = extractSpeechJsonErrorText(root);
      if (this.finishSent && this.isCommitEmptyError(code, detail)) {
        if (this.pendingCommits > 0) {
          this.pendingCommits -= 1;
        }
        if (
          this.config.protocol === StreamingSpeechProtocol.DASHSCOPE_QWEN_REALTIME_WS ||
          this.pendingCommits === 0
        ) {
          this.finishCleanly(ws);
        }
        return;
      }
      const msg: string = detail.trim().length > 0 ? detail : 'Realtime ASR error.';
      this.fail(sanitizeSpeechErrorMessage(msg, 0, this.config.apiKey));
    }
  }

  private handleInferenceMessage(ws: webSocket.WebSocket, root: Record<string, Object>): void {
    const header: Record<string, Object> | null = JsonFieldReader.obj(root, 'header');
    if (header === null) {
      return;
    }
    const event: string = JsonFieldReader.str(header, 'event').trim();
    if (event === 'task-started') {
      this.markReady(ws);
      return;
    }
    if (event === 'result-generated') {
      const payload: Record<string, Object> | null = JsonFieldReader.obj(root, 'payload');
      const output: Record<string, Object> | null = payload !== null ? JsonFieldReader.obj(payload, 'output') : null;
      const sentence: Record<string, Object> | null = output !== null ? JsonFieldReader.obj(output, 'sentence') : null;
      if (sentence === null) {
        return;
      }
      if (JsonFieldReader.bool(sentence, 'heartbeat', false)) {
        return;
      }
      const rawText: string = JsonFieldReader.str(sentence, 'text');
      const clean: string = VoiceSpeechSupport.sanitizeRecognizedText(rawText);
      const hasSentenceEnd: boolean = sentence['sentence_end'] !== undefined && sentence['sentence_end'] !== null;
      const hasEndTime: boolean = sentence['end_time'] !== undefined && sentence['end_time'] !== null;
      const sentenceEnd: boolean = hasSentenceEnd
        ? JsonFieldReader.bool(sentence, 'sentence_end', false)
        : hasEndTime;
      const sid: string = JsonFieldReader.str(sentence, 'sentence_id').trim();
      const segId: string = sid.length > 0 ? `ds-${sid}` : `ds-${this.inferenceSegmentSeq}`;
      if (clean.length > 0) {
        this.emitResult({ segmentId: segId, text: clean, isFinal: sentenceEnd });
      }
      if (sentenceEnd) {
        this.inferenceSegmentSeq += 1;
      }
      return;
    }
    if (event === 'task-finished') {
      this.finishCleanly(ws);
      return;
    }
    if (event === 'task-failed') {
      const msg: string = JsonFieldReader.str(header, 'error_message').trim();
      const code: string = JsonFieldReader.str(header, 'error_code').trim();
      const detail: string = msg.length > 0 ? msg : (code.length > 0 ? code : 'DashScope ASR task failed.');
      this.fail(sanitizeSpeechErrorMessage(detail, 0, this.config.apiKey));
    }
  }

  private isCommitEmptyError(code: string, detail: string): boolean {
    const lowerDetail: string = detail.toLowerCase();
    return code === 'input_audio_buffer_commit_empty' ||
      (lowerDetail.includes('commit') && lowerDetail.includes('empty')) ||
      lowerDetail.includes('buffer too small');
  }

  private emitResult(result: StreamingSpeechResult): void {
    if (this.callbacks.onResult !== undefined) {
      try {
        this.callbacks.onResult(result);
      } catch (_) {
      }
    }
  }

  private finishCleanly(ws: webSocket.WebSocket | null): void {
    if (this.aborted || this.terminalNotified) {
      return;
    }
    this.terminalNotified = true;
    this.clearAllTimers();
    this.activeWs = null;
    this.detachAndCloseSocket(ws, 'normal_finish');
    if (this.callbacks.onFinished !== undefined) {
      try {
        this.callbacks.onFinished();
      } catch (_) {
      }
    }
  }

  private fail(safeError: string): void {
    if (this.aborted || this.terminalNotified) {
      return;
    }
    this.terminalNotified = true;
    this.clearAllTimers();
    const ws: webSocket.WebSocket | null = this.activeWs;
    this.activeWs = null;
    this.detachAndCloseSocket(ws, 'error');
    if (this.callbacks.onError !== undefined) {
      try {
        this.callbacks.onError(safeError);
      } catch (_) {
      }
    }
  }

  private detachAndCloseSocket(ws: webSocket.WebSocket | null, reason: string): void {
    if (ws === null) {
      return;
    }
    try {
      ws.off('open');
      ws.off('message');
      ws.off('close');
      ws.off('error');
    } catch (_) {
    }
    try {
      ws.close({ code: 1000, reason: reason }).catch(() => {});
    } catch (_) {
    }
  }

  private sendJsonSafe(ws: webSocket.WebSocket, payload: Object): void {
    try {
      ws.send(JSON.stringify(payload)).catch(() => {});
    } catch (_) {
    }
  }

  private armConnectTimer(delayMs: number): void {
    this.clearConnectTimer();
    this.connectTimerId = setTimeout(() => {
      this.connectTimerId = -1;
      if (!this.aborted && !this.terminalNotified && !this.ready) {
        this.fail(localizedText('WebSocket 语音连接超时', 'WebSocket connection timed out.'));
      }
    }, delayMs);
  }

  private clearConnectTimer(): void {
    if (this.connectTimerId >= 0) {
      clearTimeout(this.connectTimerId);
      this.connectTimerId = -1;
    }
  }

  private armFinishTimer(delayMs: number, action: () => void): void {
    this.clearFinishTimer();
    this.finishTimerId = setTimeout(() => {
      this.finishTimerId = -1;
      action();
    }, delayMs);
  }

  private clearFinishTimer(): void {
    if (this.finishTimerId >= 0) {
      clearTimeout(this.finishTimerId);
      this.finishTimerId = -1;
    }
  }

  private clearSessionUpdateFallbackTimer(): void {
    if (this.sessionUpdateFallbackTimerId >= 0) {
      clearTimeout(this.sessionUpdateFallbackTimerId);
      this.sessionUpdateFallbackTimerId = -1;
    }
  }

  private clearAllTimers(): void {
    this.clearConnectTimer();
    this.clearFinishTimer();
    this.clearSessionUpdateFallbackTimer();
  }
}

export async function probeWebSocketEndpoint(options: WebSocketProbeOptions): Promise<CopilotProbeResultUi> {
  const startMs: number = Date.now();
  const cleanKey: string = options.apiKey.trim();
  const allowCleartext: boolean = options.allowCleartextHttp === true;
  let plan: StreamingSpeechPlan;
  try {
    plan = StreamingSpeechPlanner.plan(
      options.endpoint,
      options.model,
      options.usedCustomEndpoint === true,
      allowCleartext
    );
  } catch (err) {
    const rawMsg: string = err instanceof Error ? err.message : AppStrings.get('copilot_voice_not_configured');
    return {
      ok: false,
      probing: false,
      statusCode: 0,
      latencyMs: 0,
      message: sanitizeSpeechErrorMessage(rawMsg, 0, cleanKey)
    };
  }

  if (plan.unsupportedReason.length > 0) {
    return {
      ok: false,
      probing: false,
      statusCode: 0,
      latencyMs: 0,
      message: plan.unsupportedReason
    };
  }

  if (plan.wsProtocol === null) {
    return {
      ok: false,
      probing: false,
      statusCode: 0,
      latencyMs: 0,
      message: localizedText('当前模型不属于 WebSocket 流式协议', 'Selected endpoint/model does not use WebSocket streaming.')
    };
  }

  const httpEquiv: string = toHttpEquivalentUriString(plan.resolvedUrl);
  const parts: ParsedSpeechUrlParts | null = parseSpeechUrlParts(httpEquiv);
  const isLoopback: boolean = parts !== null && AiModelCapabilitiesResolver.isLoopbackHost(parts.host);
  let validatedKey: string = '';
  try {
    validatedKey = validateSpeechApiKey(cleanKey, isLoopback);
  } catch (err) {
    const rawMsg: string = err instanceof Error ? err.message : AppStrings.get('copilot_voice_not_configured');
    return {
      ok: false,
      probing: false,
      statusCode: 0,
      latencyMs: 0,
      message: sanitizeSpeechErrorMessage(rawMsg, 0, cleanKey)
    };
  }

  const connectTimeoutMs: number = clampConnectTimeout(options.connectTimeoutMs);
  const idleTimeoutMs: number = clampIdleTimeout(options.idleTimeoutMs);
  const overallTimeoutMs: number = Math.max(5000, Math.min(64000, connectTimeoutMs + 4000));

  return new Promise<CopilotProbeResultUi>((resolve) => {
    let settled: boolean = false;
    let cancelledByCaller: boolean = false;
    let sawReady: boolean = false;
    let recognizedText: string = '';
    let timeoutId: number = -1;
    let session: StreamingSpeechSession | null = null;

    const finishWithResult = (res: CopilotProbeResultUi): void => {
      if (settled) {
        return;
      }
      settled = true;
      if (timeoutId >= 0) {
        clearTimeout(timeoutId);
        timeoutId = -1;
      }
      resolve(res);
    };

    const elapsedMs = (): number => Math.max(1, Date.now() - startMs);

    const cfg: StreamingSpeechConfig = {
      protocol: plan.wsProtocol!,
      endpointUrl: plan.resolvedUrl,
      apiKey: validatedKey,
      model: plan.effectiveModel,
      language: VoiceSpeechSupport.normalizeSpeechLanguage(options.languageTag ?? 'zh-CN'),
      prompt: (options.prompt ?? '').trim().slice(0, MAX_PROMPT_LEN),
      customHeaders: options.customHeaders,
      enableServerVad: false,
      connectTimeoutMs: connectTimeoutMs,
      idleTimeoutMs: idleTimeoutMs,
      allowCleartextHttp: allowCleartext
    };

    session = new StreamingSpeechSession(cfg, {
      onReady: (): void => {
        sawReady = true;
      },
      onResult: (result: StreamingSpeechResult): void => {
        sawReady = true;
        const clean: string = result.text.trim();
        if (clean.length > 0) {
          recognizedText = clean;
        }
      },
      onError: (safeError: string): void => {
        const msg: string = cancelledByCaller
          ? localizedText('请求已取消', 'Request cancelled.')
          : safeError;
        finishWithResult({
          ok: false,
          probing: false,
          statusCode: 0,
          latencyMs: elapsedMs(),
          message: msg
        });
      },
      onFinished: (): void => {
        const latency: number = elapsedMs();
        if (cancelledByCaller) {
          finishWithResult({
            ok: false,
            probing: false,
            statusCode: 0,
            latencyMs: latency,
            message: localizedText('请求已取消', 'Request cancelled.')
          });
          return;
        }
        if (!sawReady) {
          finishWithResult({
            ok: false,
            probing: false,
            statusCode: 0,
            latencyMs: latency,
            message: localizedText(
              '语音连接在会话就绪前已关闭',
              'WebSocket closed before speech session became ready.'
            )
          });
          return;
        }
        const rec: string = recognizedText.trim();
        const okMsg: string = rec.length > 0
          ? localizedText(
              `流式语音测试通过 (${plan.effectiveModel} · "${rec.slice(0, 32)}" · ${latency}ms)`,
              `Streaming speech probe succeeded (${plan.effectiveModel} · "${rec.slice(0, 32)}" · ${latency}ms).`
            )
          : localizedText(
              `流式语音连接成功 (${plan.effectiveModel} · ${latency}ms)`,
              `Streaming speech probe succeeded (${plan.effectiveModel} · ${latency}ms).`
            );
        finishWithResult({
          ok: true,
          probing: false,
          statusCode: 101,
          latencyMs: latency,
          message: okMsg
        });
      }
    });

    if (options.onCancelRegister !== undefined) {
      options.onCancelRegister(() => {
        cancelledByCaller = true;
        if (session !== null) {
          session.abort();
        }
        finishWithResult({
          ok: false,
          probing: false,
          statusCode: 0,
          latencyMs: elapsedMs(),
          message: localizedText('请求已取消', 'Request cancelled.')
        });
      });
    }

    timeoutId = setTimeout(() => {
      timeoutId = -1;
      if (!settled && session !== null) {
        session.abort();
        finishWithResult({
          ok: false,
          probing: false,
          statusCode: 0,
          latencyMs: elapsedMs(),
          message: localizedText('WebSocket 语音测试超时', 'WebSocket connection timed out.')
        });
      }
    }, overallTimeoutMs);

    session.start();
    const probePcmBytes: Uint8Array = SpeechProbeAudio.buildProbePcm16kBytes();
    const chunkBytes: number = 3200; // 100ms @ 16kHz PCM16
    for (let offset: number = 0; offset < probePcmBytes.byteLength; offset += chunkBytes) {
      const end: number = Math.min(probePcmBytes.byteLength, offset + chunkBytes);
      session.pushPcm16Bytes(probePcmBytes.subarray(offset, end), 16000);
    }
    session.finish();
  });
}

export class VoiceSpeechSupport {
  public static readonly SAMPLE_RATE_HZ: number = 16000;
  public static readonly MAX_RECORD_SECONDS: number = 60;
  public static readonly MAX_PCM_SAMPLES: number = 16000 * 60;
  public static readonly MIN_SPEECH_SAMPLES: number = 16000 / 4;

  public static classifySpeechModel(
    modelId: string,
    endpointHost: string
  ): SpeechModelClassification {
    const norm: string = normalizeModelBasename(modelId);
    if (norm.length === 0) {
      return {
        kind: SpeechModelClass.UNKNOWN,
        dedicatedAsr: false,
        usableForSyncHttp: false
      };
    }

    const dashscope: boolean = AiModelCapabilitiesResolver.isDashScopeHost(endpointHost);
    const volcengineArk: boolean = AiModelCapabilitiesResolver.isVolcengineArkHost(endpointHost);

    if (
      norm.includes('tts') ||
      norm.startsWith('cosyvoice') ||
      norm.startsWith('speech-') ||
      norm.includes('-speech') ||
      norm.startsWith('eleven_')
    ) {
      return {
        kind: SpeechModelClass.TTS_ONLY,
        dedicatedAsr: false,
        usableForSyncHttp: false
      };
    }

    const openAiTranscribe: boolean = norm.startsWith('whisper') ||
      norm.includes('-whisper') ||
      norm.includes('-transcribe');
    const qwenAsr: boolean = norm.startsWith('qwen3-asr') ||
      (norm.includes('qwen') && norm.includes('asr'));
    const genericAsr: boolean = norm.endsWith('-asr') ||
      norm.includes('-asr-') ||
      norm.startsWith('asr-');
    const sharedAsrFamily: boolean = norm.startsWith('fun-asr') ||
      norm.startsWith('paraformer') ||
      norm.startsWith('sensevoice');
    const teleSpeechAsr: boolean = norm === 'telespeechasr' ||
      norm.startsWith('telespeechasr-') ||
      norm.startsWith('telespeech-asr');
    const gummyRealtime: boolean = norm.startsWith('gummy') &&
      (norm.includes('-realtime') || norm.includes('_realtime'));
    const dedicatedAsr: boolean = openAiTranscribe ||
      qwenAsr ||
      genericAsr ||
      sharedAsrFamily ||
      teleSpeechAsr ||
      gummyRealtime;

    if (
      norm.includes('-realtime') ||
      norm.includes('_realtime') ||
      norm.includes('-live-transcribe') ||
      norm.includes('-stream') ||
      norm.startsWith('stream-') ||
      (qwenAsr && norm.endsWith('-message')) ||
      norm.includes('-s2s-') ||
      norm.includes('-livetranslate')
    ) {
      return {
        kind: SpeechModelClass.REALTIME_STREAM,
        dedicatedAsr: dedicatedAsr,
        usableForSyncHttp: false
      };
    }

    const dashScopeAsyncOnly: boolean = dashscope && sharedAsrFamily;
    if (norm.includes('-filetrans') || norm.includes('-async') || dashScopeAsyncOnly) {
      return {
        kind: SpeechModelClass.ASYNC_FILETRANS,
        dedicatedAsr: true,
        usableForSyncHttp: false
      };
    }

    const qwenAudioOrOmni: boolean = !qwenAsr && (
      norm === 'qwen-audio' ||
      norm.startsWith('qwen-audio-') ||
      norm === 'qwen2-audio' ||
      norm.startsWith('qwen2-audio-') ||
      norm.includes('-omni') ||
      norm.startsWith('omni-')
    );
    if (qwenAudioOrOmni) {
      return {
        kind: SpeechModelClass.AUDIO_UNDERSTANDING,
        dedicatedAsr: false,
        usableForSyncHttp: false
      };
    }

    const doubaoSeedAudio: boolean = isDoubaoSeedAudioModel(norm);
    let kind: SpeechModelClass = SpeechModelClass.SYNC_MULTIPART;
    if (openAiTranscribe || sharedAsrFamily || teleSpeechAsr) {
      kind = SpeechModelClass.SYNC_MULTIPART;
    } else if (qwenAsr || doubaoSeedAudio || dashscope || volcengineArk) {
      kind = SpeechModelClass.SYNC_CHAT_INPUT_AUDIO;
    }

    return {
      kind: kind,
      dedicatedAsr: dedicatedAsr,
      usableForSyncHttp: true
    };
  }

  public static inferDefaultSpeechModel(resolvedUrl: string): string {
    const trimmed: string = resolvedUrl.trim();
    if (trimmed.length === 0) {
      return 'whisper-1';
    }
    const parts: ParsedSpeechUrlParts | null = parseSpeechUrlParts(trimmed);
    if (parts === null) {
      return 'whisper-1';
    }
    const scheme: string = parts.scheme;
    const host: string = parts.host;
    const path: string = parts.path.toLowerCase();

    if (host === 'bigmodel.cn' || host.endsWith('.bigmodel.cn')) {
      return 'glm-asr-2512';
    }
    if (host === 'groq.com' || host.endsWith('.groq.com')) {
      return 'whisper-large-v3-turbo';
    }
    if (
      host === 'siliconflow.cn' ||
      host.endsWith('.siliconflow.cn') ||
      host === 'siliconflow.com' ||
      host.endsWith('.siliconflow.com')
    ) {
      return 'FunAudioLLM/SenseVoiceSmall';
    }
    if (AiModelCapabilitiesResolver.isDashScopeHost(host)) {
      if ((scheme === 'ws' || scheme === 'wss') && path.includes('/inference')) {
        return 'paraformer-realtime-v2';
      }
      if ((scheme === 'ws' || scheme === 'wss') && path.includes('/realtime')) {
        return 'qwen3-asr-flash-realtime';
      }
      return 'qwen3-asr-flash';
    }
    if (AiModelCapabilitiesResolver.isVolcengineArkHost(host)) {
      return 'doubao-seed-2-1-lite-260915';
    }
    return 'whisper-1';
  }

  public static resolveSpeechEndpointPlan(
    endpoint: string,
    model: string,
    usedCustomEndpoint: boolean = false,
    allowCleartextHttp: boolean = false
  ): StreamingSpeechPlan {
    return StreamingSpeechPlanner.plan(endpoint, model, usedCustomEndpoint, allowCleartextHttp);
  }

  public static sanitizeRecognizedText(rawText: string): string {
    const noTags: string = rawText.replace(SENSEVOICE_TAG_REGEX, ' ');
    const redacted: string = SafeLogRedactor.redactText(noTags).trim();
    return redacted.length > 2000 ? redacted.substring(0, 2000) : redacted;
  }

  public static normalizeSpeechLanguage(languageTag: string): string {
    const lower: string = languageTag.trim().toLowerCase();
    if (lower.length === 0 || lower === 'auto') {
      return '';
    }
    const dashIdx: number = lower.indexOf('-');
    const underIdx: number = lower.indexOf('_');
    let splitIdx: number = lower.length;
    if (dashIdx >= 0) {
      splitIdx = Math.min(splitIdx, dashIdx);
    }
    if (underIdx >= 0) {
      splitIdx = Math.min(splitIdx, underIdx);
    }
    const primary: string = lower.substring(0, splitIdx).trim();
    return primary === 'auto' ? '' : primary;
  }

  public static downsampleTo16kMono(
    pcm: Int16Array,
    sourceRate: number,
    sourceChannels: number
  ): Int16Array {
    if (pcm.length === 0 || sourceRate <= 0 || sourceChannels <= 0) {
      return new Int16Array(0);
    }
    let mono: Int16Array;
    if (sourceChannels === 1) {
      mono = pcm;
    } else {
      const frames: number = Math.floor(pcm.length / sourceChannels);
      if (frames <= 0) {
        return new Int16Array(0);
      }
      mono = new Int16Array(frames);
      for (let i: number = 0; i < frames; i++) {
        let acc: number = 0;
        const base: number = i * sourceChannels;
        for (let ch: number = 0; ch < sourceChannels; ch++) {
          acc += pcm[base + ch];
        }
        mono[i] = Math.trunc(acc / sourceChannels);
      }
    }
    if (sourceRate === VoiceSpeechSupport.SAMPLE_RATE_HZ) {
      return mono;
    }
    return StreamingSpeechSession.resampleMonoPcm16(
      mono,
      mono.length,
      sourceRate,
      VoiceSpeechSupport.SAMPLE_RATE_HZ
    );
  }

  public static encodePcm16ToWavBytes(
    pcm16k: Int16Array,
    sampleRateHz: number = 16000
  ): Uint8Array {
    return SpeechProbeAudio.encodePcm16ToWavBytes(pcm16k, sampleRateHz);
  }

  public static formatTranscriptionHttpError(
    httpStatus: number,
    rawDetail: string,
    usedCustomEndpoint: boolean,
    apiKey: string = ''
  ): string {
    const sanitized: string = sanitizeSpeechErrorMessage(rawDetail, httpStatus, apiKey);
    if (httpStatus === 404 || httpStatus === 405) {
      if (usedCustomEndpoint) {
        return localizedText(
          `未找到自定义语音接口 (HTTP ${httpStatus})，请检查接口地址与路径`,
          `Speech endpoint not found (HTTP ${httpStatus}); check your custom path.`
        );
      }
      return localizedText(
        `当前服务端点不支持该语音转写协议 (HTTP ${httpStatus})`,
        `This endpoint does not support the speech transcription protocol (HTTP ${httpStatus}).`
      );
    }
    if (httpStatus === 401 || httpStatus === 403) {
      return localizedText(
        `语音服务鉴权失败 (HTTP ${httpStatus})，请检查 API Key 或自定义请求头`,
        `Speech authentication failed (HTTP ${httpStatus}); check API key or custom headers.`
      );
    }
    if (httpStatus === 400) {
      return localizedText(
        `语音转写请求无效：${sanitized}`,
        `Invalid speech transcription request: ${sanitized}`
      );
    }
    return localizedText(
      `语音转写失败：${sanitized}`,
      `Speech transcription failed: ${sanitized}`
    );
  }

  public static parseTranscriptionPayload(bodyText: string): string {
    const trimmed: string = bodyText.trim();
    if (trimmed.length === 0) {
      return '';
    }
    const root: Record<string, Object> | null = JsonFieldReader.parseRecord(trimmed);
    if (root === null) {
      return VoiceSpeechSupport.sanitizeRecognizedText(trimmed);
    }

    const errVal: Object | undefined = root['error'];
    if (errVal !== undefined && errVal !== null && errVal !== false) {
      throw new Error(extractSpeechJsonErrorText(root));
    }

    const codeVal: string = JsonFieldReader.str(root, 'code').trim();
    const hasPayloadFields: boolean = root['output'] !== undefined ||
      root['choices'] !== undefined ||
      root['text'] !== undefined;
    if (codeVal.length > 0 && !hasPayloadFields) {
      const msg: string = extractSpeechJsonErrorText(root).trim();
      throw new Error(msg.length > 0 ? msg : codeVal);
    }

    let direct: string = JsonFieldReader.str(root, 'text').trim();
    if (direct.length === 0) {
      direct = JsonFieldReader.str(root, 'transcript').trim();
    }
    if (direct.length === 0) {
      direct = JsonFieldReader.str(root, 'transcription').trim();
    }
    if (direct.length === 0) {
      direct = JsonFieldReader.str(root, 'output_text').trim();
    }
    if (direct.length === 0) {
      const dataRec: Record<string, Object> | null = JsonFieldReader.obj(root, 'data');
      if (dataRec !== null) {
        direct = JsonFieldReader.str(dataRec, 'text').trim();
      }
    }
    if (direct.length > 0) {
      return VoiceSpeechSupport.sanitizeRecognizedText(direct);
    }

    const choices: Array<Object> = JsonFieldReader.arr(root, 'choices');
    if (choices.length > 0) {
      const firstChoice: Record<string, Object> | null = JsonFieldReader.asRecord(choices[0]);
      if (firstChoice !== null) {
        const msgRec: Record<string, Object> | null = JsonFieldReader.obj(firstChoice, 'message');
        const choiceContent: string = msgRec !== null
          ? extractContentTextValue(msgRec['content']).trim()
          : '';
        if (choiceContent.length > 0) {
          return VoiceSpeechSupport.sanitizeRecognizedText(choiceContent);
        }
        const choiceText: string = JsonFieldReader.str(firstChoice, 'text').trim();
        if (choiceText.length > 0) {
          return VoiceSpeechSupport.sanitizeRecognizedText(choiceText);
        }
      }
    }

    const outputObj: Record<string, Object> | null = JsonFieldReader.obj(root, 'output');
    if (outputObj !== null) {
      const outputChoices: Array<Object> = JsonFieldReader.arr(outputObj, 'choices');
      if (outputChoices.length > 0) {
        const firstOut: Record<string, Object> | null = JsonFieldReader.asRecord(outputChoices[0]);
        if (firstOut !== null) {
          const outMsg: Record<string, Object> | null = JsonFieldReader.obj(firstOut, 'message');
          const outContent: string = outMsg !== null
            ? extractContentTextValue(outMsg['content']).trim()
            : '';
          if (outContent.length > 0) {
            return VoiceSpeechSupport.sanitizeRecognizedText(outContent);
          }
        }
      }
      const outText: string = JsonFieldReader.str(outputObj, 'text').trim();
      if (outText.length > 0) {
        return VoiceSpeechSupport.sanitizeRecognizedText(outText);
      }
    }

    return '';
  }

  public static probeSystemSpeechCapability(languageTag: string = 'zh-CN'): SystemSpeechCapabilityStatus {
    const normLang: string = VoiceSpeechSupport.normalizeSpeechLanguage(languageTag);
    if (normLang.length > 0 && normLang !== 'zh') {
      return SystemSpeechCapabilityStatus.UNAVAILABLE;
    }
    if (cachedSystemSpeechStatus !== null) {
      return cachedSystemSpeechStatus;
    }
    return SystemSpeechCapabilityStatus.ON_DEVICE;
  }

  public static async probeSystemSpeechCapabilityAsync(
    languageTag: string = 'zh-CN',
    isEngineBusyFn?: () => boolean
  ): Promise<SystemSpeechCapabilityStatus> {
    const normLang: string = VoiceSpeechSupport.normalizeSpeechLanguage(languageTag);
    if (normLang.length > 0 && normLang !== 'zh') {
      return SystemSpeechCapabilityStatus.UNAVAILABLE;
    }
    if (isEngineBusyFn !== undefined && isEngineBusyFn()) {
      cachedSystemSpeechStatus = SystemSpeechCapabilityStatus.ON_DEVICE;
      return SystemSpeechCapabilityStatus.ON_DEVICE;
    }
    let testEngine: speechRecognizer.SpeechRecognitionEngine | null = null;
    try {
      const extra: Record<string, Object> = {};
      extra['locate'] = 'CN';
      extra['recognizerMode'] = 'short';
      testEngine = await speechRecognizer.createEngine({
        language: 'zh-CN',
        online: 1,
        extraParams: extra
      });
      cachedSystemSpeechStatus = SystemSpeechCapabilityStatus.ON_DEVICE;
      return SystemSpeechCapabilityStatus.ON_DEVICE;
    } catch (_) {
      cachedSystemSpeechStatus = SystemSpeechCapabilityStatus.UNAVAILABLE;
      return SystemSpeechCapabilityStatus.UNAVAILABLE;
    } finally {
      if (testEngine !== null) {
        try {
          testEngine.shutdown();
        } catch (_) {
        }
      }
    }
  }

  public static markSystemSpeechUnavailable(): void {
    cachedSystemSpeechStatus = SystemSpeechCapabilityStatus.UNAVAILABLE;
  }

  public static async transcribeAudioMultiProtocol(
    options: TranscribeAudioOptions
  ): Promise<SpeechTranscriptionResult> {
    const cleanKey: string = options.apiKey.trim();
    const allowCleartext: boolean = options.allowCleartextHttp === true;
    const usedCustom: boolean = options.usedCustomEndpoint === true;
    const languageTag: string = options.languageTag ?? 'zh-CN';
    const prompt: string = (options.prompt ?? '').trim().slice(0, MAX_PROMPT_LEN);

    let wavBytes: Uint8Array;
    if (options.wavBytes !== undefined) {
      wavBytes = options.wavBytes;
    } else if (options.pcm16kSamples !== undefined) {
      wavBytes = VoiceSpeechSupport.encodePcm16ToWavBytes(
        options.pcm16kSamples,
        options.sampleRateHz ?? VoiceSpeechSupport.SAMPLE_RATE_HZ
      );
    } else {
      return {
        ok: false,
        text: '',
        statusCode: 0,
        protocol: SpeechWireProtocol.MULTIPART_TRANSCRIPTIONS,
        effectiveModel: options.model.trim(),
        usedFallback: false,
        errorMessage: localizedText('音频数据不能为空', 'Audio payload cannot be empty.')
      };
    }

    if (wavBytes.byteLength < 45 || wavBytes.byteLength > MAX_TRANSCRIPTION_WAV_BYTES) {
      return {
        ok: false,
        text: '',
        statusCode: 0,
        protocol: SpeechWireProtocol.MULTIPART_TRANSCRIPTIONS,
        effectiveModel: options.model.trim(),
        usedFallback: false,
        errorMessage: localizedText('音频负载大小超出允许范围', 'Invalid WAV audio payload size.')
      };
    }

    let plan: StreamingSpeechPlan;
    try {
      plan = StreamingSpeechPlanner.plan(options.endpoint, options.model, usedCustom, allowCleartext);
    } catch (err) {
      const msg: string = err instanceof Error ? err.message : AppStrings.get('copilot_voice_not_configured');
      return {
        ok: false,
        text: '',
        statusCode: 0,
        protocol: SpeechWireProtocol.MULTIPART_TRANSCRIPTIONS,
        effectiveModel: options.model.trim(),
        usedFallback: false,
        errorMessage: sanitizeSpeechErrorMessage(msg, 0, cleanKey)
      };
    }

    if (plan.unsupportedReason.length > 0) {
      return {
        ok: false,
        text: '',
        statusCode: 0,
        protocol: plan.protocol,
        effectiveModel: plan.effectiveModel,
        usedFallback: false,
        errorMessage: plan.unsupportedReason
      };
    }

    if (plan.isStreamingWs) {
      return {
        ok: false,
        text: '',
        statusCode: 0,
        protocol: plan.protocol,
        effectiveModel: plan.effectiveModel,
        usedFallback: false,
        errorMessage: localizedText(
          '实时流式模型需要通过 WebSocket 会话传输',
          'Streaming WebSocket model requires WebSocket transport.'
        )
      };
    }

    const connectTimeout: number = clampConnectTimeout(options.connectTimeoutMs);
    const readTimeout: number = clampIdleTimeout(options.idleTimeoutMs);

    const primaryRes: SpeechTranscriptionResult = await VoiceSpeechSupport.executeSingleHttpTranscription(
      plan.protocol,
      plan.resolvedUrl,
      cleanKey,
      plan.effectiveModel,
      plan.dedicatedAsr,
      languageTag,
      wavBytes,
      prompt,
      options.customHeaders ?? {},
      usedCustom,
      allowCleartext,
      connectTimeout,
      readTimeout,
      false,
      options.onHandle
    );

    if (
      !primaryRes.ok &&
      plan.protocol === SpeechWireProtocol.CHAT_COMPLETIONS_INPUT_AUDIO &&
      plan.fallbackUrl.length > 0 &&
      (
        primaryRes.statusCode === 400 ||
        primaryRes.statusCode === 404 ||
        primaryRes.statusCode === 405 ||
        primaryRes.statusCode === 422
      )
    ) {
      return VoiceSpeechSupport.executeSingleHttpTranscription(
        SpeechWireProtocol.DASHSCOPE_MULTIMODAL_GENERATION,
        plan.fallbackUrl,
        cleanKey,
        plan.effectiveModel,
        true,
        languageTag,
        wavBytes,
        prompt,
        options.customHeaders ?? {},
        usedCustom,
        allowCleartext,
        connectTimeout,
        readTimeout,
        true,
        options.onHandle
      );
    }

    return primaryRes;
  }

  public static async probeTranscriptionEndpoint(
    options: TranscriptionProbeOptions
  ): Promise<CopilotProbeResultUi> {
    const startMs: number = Date.now();
    const cleanKey: string = options.apiKey.trim();
    const allowCleartext: boolean = options.allowCleartextHttp === true;
    const usedCustom: boolean = options.usedCustomEndpoint === true;
    const languageTag: string = options.languageTag ?? 'zh-CN';

    let plan: StreamingSpeechPlan;
    try {
      plan = StreamingSpeechPlanner.plan(options.endpoint, options.model, usedCustom, allowCleartext);
    } catch (err) {
      const rawErr: string = err instanceof Error ? err.message : AppStrings.get('copilot_voice_not_configured');
      return {
        ok: false,
        probing: false,
        statusCode: 0,
        latencyMs: 0,
        message: sanitizeSpeechErrorMessage(rawErr, 0, cleanKey)
      };
    }

    if (plan.unsupportedReason.length > 0) {
      return {
        ok: false,
        probing: false,
        statusCode: 0,
        latencyMs: 0,
        message: plan.unsupportedReason
      };
    }

    if (plan.isStreamingWs) {
      return probeWebSocketEndpoint({
        endpoint: options.endpoint,
        apiKey: cleanKey,
        model: options.model,
        languageTag: languageTag,
        usedCustomEndpoint: usedCustom,
        allowCleartextHttp: allowCleartext,
        prompt: options.prompt,
        customHeaders: options.customHeaders,
        connectTimeoutMs: options.connectTimeoutMs,
        idleTimeoutMs: options.idleTimeoutMs,
        onCancelRegister: options.onCancelRegister
      });
    }

    const probeWav: Uint8Array = SpeechProbeAudio.buildProbeWavBytes();
    const res: SpeechTranscriptionResult = await VoiceSpeechSupport.transcribeAudioMultiProtocol({
      endpoint: options.endpoint,
      apiKey: cleanKey,
      model: options.model,
      languageTag: languageTag,
      prompt: options.prompt,
      customHeaders: options.customHeaders,
      wavBytes: probeWav,
      usedCustomEndpoint: usedCustom,
      allowCleartextHttp: allowCleartext,
      connectTimeoutMs: options.connectTimeoutMs,
      idleTimeoutMs: options.idleTimeoutMs,
      onHandle: options.onHandle
    });

    const latencyMs: number = Math.max(1, Date.now() - startMs);
    if (!res.ok) {
      return {
        ok: false,
        probing: false,
        statusCode: res.statusCode,
        latencyMs: latencyMs,
        message: res.errorMessage
      };
    }

    const preview: string = res.text.trim().slice(0, 32);
    const okMessage: string = preview.length > 0
      ? localizedText(
          `语音服务连通性测试通过 (${res.effectiveModel} · "${preview}" · ${latencyMs}ms)`,
          `Speech endpoint verified (${res.effectiveModel} · "${preview}" · ${latencyMs}ms).`
        )
      : localizedText(
          `语音服务连通性测试通过 (${res.effectiveModel} · ${latencyMs}ms)`,
          `Speech endpoint verified (${res.effectiveModel} · ${latencyMs}ms).`
        );

    return {
      ok: true,
      probing: false,
      statusCode: res.statusCode,
      latencyMs: latencyMs,
      message: okMessage
    };
  }

  private static async executeSingleHttpTranscription(
    protocol: SpeechWireProtocol,
    targetUrl: string,
    apiKey: string,
    effectiveModel: string,
    dedicatedAsr: boolean,
    languageTag: string,
    wavBytes: Uint8Array,
    prompt: string,
    customHeaders: Record<string, string>,
    usedCustomEndpoint: boolean,
    allowCleartextHttp: boolean,
    connectTimeoutMs: number,
    readTimeoutMs: number,
    usedFallback: boolean,
    onHandle?: (req: http.HttpRequest | null) => void
  ): Promise<SpeechTranscriptionResult> {
    const parts: ParsedSpeechUrlParts | null = parseSpeechUrlParts(targetUrl);
    if (parts === null) {
      return {
        ok: false,
        text: '',
        statusCode: 0,
        protocol: protocol,
        effectiveModel: effectiveModel,
        usedFallback: usedFallback,
        errorMessage: localizedText('无效的语音服务端点地址', 'Invalid speech endpoint URL.')
      };
    }
    const isLoopback: boolean = AiModelCapabilitiesResolver.isLoopbackHost(parts.host);
    let cleanKey: string = '';
    try {
      cleanKey = validateSpeechApiKey(apiKey, isLoopback);
    } catch (err) {
      const msg: string = err instanceof Error ? err.message : AppStrings.get('copilot_voice_not_configured');
      return {
        ok: false,
        text: '',
        statusCode: 0,
        protocol: protocol,
        effectiveModel: effectiveModel,
        usedFallback: usedFallback,
        errorMessage: sanitizeSpeechErrorMessage(msg, 0, apiKey)
      };
    }

    const reqHeaders: Record<string, string> = {};
    reqHeaders['Accept'] = 'application/json';
    reqHeaders['Cache-Control'] = 'no-cache';

    const requestOptions: http.HttpRequestOptions = {
      method: http.RequestMethod.POST,
      header: reqHeaders,
      expectDataType: http.HttpDataType.STRING,
      usingCache: false,
      connectTimeout: connectTimeoutMs,
      readTimeout: readTimeoutMs
    };

    const cleanLang: string = VoiceSpeechSupport.normalizeSpeechLanguage(languageTag);
    const base64Helper: util.Base64Helper = new util.Base64Helper();

    if (protocol === SpeechWireProtocol.DASHSCOPE_MULTIMODAL_GENERATION) {
      reqHeaders['Content-Type'] = 'application/json';
      reqHeaders['X-DashScope-SSE'] = 'disable';
      const wavDataUri: string = `data:audio/wav;base64,${base64Helper.encodeToStringSync(wavBytes)}`;
      const inputAudioObj: Record<string, Object> = {};
      inputAudioObj['data'] = wavDataUri;
      const audioPart: Record<string, Object> = {};
      audioPart['type'] = 'input_audio';
      audioPart['input_audio'] = inputAudioObj;
      const userMsg: Record<string, Object> = {};
      userMsg['role'] = 'user';
      userMsg['content'] = [audioPart];
      const inputObj: Record<string, Object> = {};
      inputObj['messages'] = [userMsg];
      const paramsObj: Record<string, Object> = {};
      paramsObj['format'] = 'wav';
      paramsObj['sample_rate'] = '16000';
      if (cleanLang.length > 0) {
        paramsObj['language'] = cleanLang;
      }
      const payload: Record<string, Object> = {};
      payload['model'] = effectiveModel;
      payload['input'] = inputObj;
      payload['parameters'] = paramsObj;
      requestOptions.extraData = JSON.stringify(payload);
    } else if (protocol === SpeechWireProtocol.CHAT_COMPLETIONS_INPUT_AUDIO) {
      reqHeaders['Content-Type'] = 'application/json';
      const modelLower: string = effectiveModel.toLowerCase();
      const isDashScope: boolean = AiModelCapabilitiesResolver.isDashScopeHost(parts.host);
      const dashScopeCompatible: boolean = isDashScope || parts.path.toLowerCase().includes('/compatible-mode/');
      const useDashScopeDataUri: boolean = dashScopeCompatible || (modelLower.includes('qwen') && modelLower.includes('asr'));
      const rawBase64: string = base64Helper.encodeToStringSync(wavBytes);
      const wavDataUri: string = `data:audio/wav;base64,${rawBase64}`;
      const dashScopeDedicatedAsr: boolean = dedicatedAsr && isDashScope;

      const audioObj: Record<string, Object> = {};
      audioObj['data'] = useDashScopeDataUri ? wavDataUri : rawBase64;
      if (!dashScopeDedicatedAsr) {
        audioObj['format'] = 'wav';
      }
      const audioPart: Record<string, Object> = {};
      audioPart['type'] = 'input_audio';
      audioPart['input_audio'] = audioObj;

      const messages: Array<Record<string, Object>> = [];
      if (!dedicatedAsr) {
        const sysMsg: Record<string, Object> = {};
        sysMsg['role'] = 'system';
        sysMsg['content'] =
          'You are a strict speech-to-text transcriber. Transcribe the user audio verbatim ' +
          'and output ONLY the recognized speech text. Do not reply conversationally, do not add ' +
          'explanations, prefixes, or commentary. If the audio contains no intelligible speech, ' +
          'output an empty string.';
        messages.push(sysMsg);
      }

      const contentParts: Array<Record<string, Object>> = [audioPart];
      if (!dedicatedAsr) {
        let instruction: string = 'Transcribe this audio verbatim.';
        if (cleanLang.length > 0) {
          instruction += ` Primary language: ${cleanLang}.`;
        }
        if (prompt.length > 0) {
          instruction += ` Context / vocabulary hint: ${prompt}`;
        }
        const textPart: Record<string, Object> = {};
        textPart['type'] = 'text';
        textPart['text'] = instruction;
        contentParts.push(textPart);
      }

      const userMsg: Record<string, Object> = {};
      userMsg['role'] = 'user';
      userMsg['content'] = contentParts;
      messages.push(userMsg);

      const payload: Record<string, Object> = {};
      payload['model'] = effectiveModel;
      payload['messages'] = messages;
      payload['stream'] = false;

      if (AiModelCapabilitiesResolver.isVolcengineArkHost(parts.host) || modelLower.startsWith('doubao-seed-')) {
        const thinkingObj: Record<string, Object> = {};
        thinkingObj['type'] = 'disabled';
        payload['thinking'] = thinkingObj;
        payload['temperature'] = 0;
      }

      if (useDashScopeDataUri && dedicatedAsr) {
        const asrOptions: Record<string, Object> = {};
        asrOptions['enable_itn'] = true;
        if (cleanLang.length > 0) {
          asrOptions['language'] = cleanLang;
        }
        payload['asr_options'] = asrOptions;
      }

      requestOptions.extraData = JSON.stringify(payload);
    } else {
      reqHeaders['Content-Type'] = 'multipart/form-data';
      const wavBuffer: ArrayBuffer = wavBytes.buffer.slice(
        wavBytes.byteOffset,
        wavBytes.byteOffset + wavBytes.byteLength
      );
      const formParts: Array<http.MultiFormData> = [
        {
          name: 'file',
          contentType: 'audio/wav',
          remoteFileName: 'dictation.wav',
          data: wavBuffer
        },
        {
          name: 'model',
          contentType: 'text/plain',
          data: effectiveModel
        },
        {
          name: 'response_format',
          contentType: 'text/plain',
          data: 'json'
        }
      ];
      if (cleanLang.length > 0) {
        formParts.push({
          name: 'language',
          contentType: 'text/plain',
          data: cleanLang
        });
      }
      if (prompt.length > 0) {
        formParts.push({
          name: 'prompt',
          contentType: 'text/plain',
          data: prompt
        });
      }
      requestOptions.multiFormDataList = formParts;
    }

    const flags: AppliedCustomHeaderFlags = AiModelCapabilitiesResolver.applyValidatedCustomHeaders(
      reqHeaders,
      customHeaders
    );
    if (!flags.hasAuthorization && cleanKey.length > 0) {
      reqHeaders['Authorization'] = `Bearer ${cleanKey}`;
    }

    try {
      const resp: http.HttpResponse = await SafeAiHttpHelper.request(
        targetUrl,
        requestOptions,
        !allowCleartextHttp,
        onHandle
      );

      if (resp.responseCode >= 300 && resp.responseCode < 400) {
        return {
          ok: false,
          text: '',
          statusCode: resp.responseCode,
          protocol: protocol,
          effectiveModel: effectiveModel,
          usedFallback: usedFallback,
          errorMessage: `HTTP redirects are blocked for security (HTTP ${resp.responseCode}).`
        };
      }

      const rawBody: string = typeof resp.result === 'string'
        ? resp.result
        : JSON.stringify(resp.result);
      const boundedBody: string = rawBody.length > MAX_TRANSCRIPTION_BODY_CHARS
        ? rawBody.slice(0, MAX_TRANSCRIPTION_BODY_CHARS)
        : rawBody;

      if (resp.responseCode < 200 || resp.responseCode >= 300) {
        const errRec: Record<string, Object> | null = JsonFieldReader.parseRecord(boundedBody);
        const jsonErr: string = errRec !== null ? extractSpeechJsonErrorText(errRec) : '';
        const rawDetail: string = jsonErr.length > 0
          ? jsonErr
          : (boundedBody.trim().length > 0 ? boundedBody.trim().slice(0, 256) : `HTTP ${resp.responseCode}`);
        return {
          ok: false,
          text: '',
          statusCode: resp.responseCode,
          protocol: protocol,
          effectiveModel: effectiveModel,
          usedFallback: usedFallback,
          errorMessage: VoiceSpeechSupport.formatTranscriptionHttpError(
            resp.responseCode,
            rawDetail,
            usedCustomEndpoint,
            cleanKey
          )
        };
      }

      const recognized: string = VoiceSpeechSupport.parseTranscriptionPayload(boundedBody);
      return {
        ok: true,
        text: recognized,
        statusCode: resp.responseCode,
        protocol: protocol,
        effectiveModel: effectiveModel,
        usedFallback: usedFallback,
        errorMessage: ''
      };
    } catch (err) {
      const rawErr: string = err instanceof Error ? err.message : String(err);
      return {
        ok: false,
        text: '',
        statusCode: 0,
        protocol: protocol,
        effectiveModel: effectiveModel,
        usedFallback: usedFallback,
        errorMessage: sanitizeSpeechErrorMessage(rawErr, 0, cleanKey)
      };
    }
  }
}
