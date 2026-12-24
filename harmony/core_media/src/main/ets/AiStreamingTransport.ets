// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { http } from '@kit.NetworkKit';
import { JSON, util } from '@kit.ArkTS';
import { BusinessNativeBridge, CohavoraLogger } from 'core_kernel';
import {
  AiAgentProfile,
  AiProtocolDialect,
  AiReasoningEffort,
  CopilotImageAttachment,
  CopilotProbeResultUi,
  copilotImageToDataUrl,
  isValidCopilotImageAttachment
} from 'core_model';
import { JsonFieldReader, SafeLogRedactor } from 'core_network';
import { AiModelCapabilitiesResolver, AppliedCustomHeaderFlags } from './AiModelCapabilities';
import { SafeAiHttpHelper } from './SafeAiHttpHelper';
import { VoiceSpeechSupport } from './StreamingSpeechClient';

const TRANSPORT_LOG_TAG: string = 'AiStreamingTransport';

export enum TurnRole {
  USER = 'user',
  ASSISTANT = 'assistant',
  TOOL = 'tool'
}

export interface StreamToolCall {
  id: string;
  name: string;
  argumentsJson: string;
  thoughtSignature?: string;
}

export interface ThinkingBlockPayload {
  type: string;
  thinking: string;
  signature?: string;
}

export interface TurnPayload {
  role: TurnRole;
  content: string;
  images?: Array<CopilotImageAttachment>;
  toolCalls?: Array<StreamToolCall>;
  toolCallId?: string;
  toolName?: string;
  thinkingBlocks?: Array<ThinkingBlockPayload>;
}

export interface StreamDelta {
  contentDelta: string;
  thinkingDelta: string;
  toolCalls: Array<StreamToolCall>;
  thinkingBlocks: Array<ThinkingBlockPayload>;
  finishReason: string;
  isDone: boolean;
}

export interface StreamCompletedMessage {
  content: string;
  thinking: string;
  toolCalls: Array<StreamToolCall>;
  thinkingBlocks: Array<ThinkingBlockPayload>;
  finishReason: string;
  followupFiltered?: boolean;
  followupParseStatus?: number;
  followupRawJson?: string;
}

export interface ThinkFilterOutput {
  content: string;
  thinking: string;
}

export interface StreamCancelHandle {
  cancel: () => void;
}

const MAX_MODEL_LEN: number = 160;
const MAX_ERROR_BODY_BYTES: number = 64 * 1024;
const MAX_NON_STREAM_BODY_BYTES: number = 4 * 1024 * 1024;
const MAX_SSE_EVENT_BYTES: number = 2 * 1024 * 1024;
const MAX_ERROR_RAW_CHARS: number = 512;
const ANTHROPIC_API_VERSION: string = '2023-06-01';

const ENDPOINT_SUFFIXES: Array<string> = [
  '/chat/completions',
  '/responses',
  '/messages',
  '/audio/transcriptions',
  '/audio/translations',
  '/transcriptions',
  '/speech-to-text',
  '/stt'
];

const GEMINI_BLOCKED_FINISH_REASONS: Array<string> = [
  'SAFETY',
  'PROHIBITED_CONTENT',
  'BLOCKLIST',
  'SPII',
  'MALFORMED_FUNCTION_CALL'
];

/**
 * Cross-chunk streaming state machine that strips `<think>...</think>` blocks
 * into `thinking` while routing normal text into `content`, flushing unclosed tags at EOF.
 */
export class ThinkTagStreamFilter {
  private buf: string = '';
  private inThink: boolean = false;

  public feed(input: string): ThinkFilterOutput {
    if (input.length === 0) {
      return { content: '', thinking: '' };
    }
    if (this.buf.length === 0 && !this.inThink && input.indexOf('<') < 0) {
      return { content: input, thinking: '' };
    }
    this.buf += input;
    let contentOut: string = '';
    let thinkingOut: string = '';

    while (this.buf.length > 0) {
      const tag: string = this.inThink ? '</think>' : '<think>';
      const pos: number = this.buf.indexOf(tag);
      if (pos >= 0) {
        const piece: string = this.buf.substring(0, pos);
        if (this.inThink) {
          thinkingOut += piece;
        } else {
          contentOut += piece;
        }
        this.buf = this.buf.substring(pos + tag.length);
        this.inThink = !this.inThink;
        continue;
      }
      const maxPrefix: number = Math.min(tag.length - 1, this.buf.length);
      let keepSuffix: number = 0;
      for (let len: number = maxPrefix; len >= 1; len--) {
        const tail: string = this.buf.substring(this.buf.length - len);
        if (tag.startsWith(tail)) {
          keepSuffix = len;
          break;
        }
      }
      const emitLen: number = this.buf.length - keepSuffix;
      if (emitLen > 0) {
        const emitted: string = this.buf.substring(0, emitLen);
        if (this.inThink) {
          thinkingOut += emitted;
        } else {
          contentOut += emitted;
        }
        this.buf = this.buf.substring(emitLen);
      }
      break;
    }

    return { content: contentOut, thinking: thinkingOut };
  }

  public flush(): ThinkFilterOutput {
    if (this.buf.length === 0) {
      return { content: '', thinking: '' };
    }
    const leftover: string = this.buf;
    this.buf = '';
    return this.inThink
      ? { content: '', thinking: leftover }
      : { content: leftover, thinking: '' };
  }
}

interface ParsedUrlParts {
  origin: string;
  host: string;
  path: string;
  query: string;
  isLoopback: boolean;
}

/**
 * Shared endpoint resolver, key validator, and error sanitizer across all 4 AI dialects and ASR.
 */
export class AiEndpointResolver {
  public static parseAllowedAiUrl(rawUrl: string, allowGeminiSseQuery: boolean = false): ParsedUrlParts {
    const trimmed: string = rawUrl.trim();
    const allowQueryFn = allowGeminiSseQuery
      ? (q: string): boolean => q === 'alt=sse'
      : undefined;
    const schemeEndPre: number = trimmed.indexOf('://');
    const qIdxPre: number = schemeEndPre >= 0 ? trimmed.indexOf('?', schemeEndPre + 3) : -1;
    const urlForUriCheck: string = (allowGeminiSseQuery && qIdxPre >= 0 && trimmed.substring(qIdxPre + 1) === 'alt=sse')
      ? trimmed.substring(0, qIdxPre)
      : trimmed;
    const allowedBySafeHelper: boolean = SafeAiHttpHelper.isSafeHttpUrl(trimmed, true, allowQueryFn);
    const allowedByResolver: boolean = AiModelCapabilitiesResolver.isAllowedAiEndpointUri(urlForUriCheck);
    if (!allowedBySafeHelper && !allowedByResolver) {
      throw new Error('HTTPS or loopback HTTP endpoint without embedded credentials, unexpected query, or fragment is required.');
    }
    const schemeEnd: number = trimmed.indexOf('://');
    const qIdx: number = trimmed.indexOf('?', schemeEnd + 3);
    const urlNoQuery: string = qIdx >= 0 ? trimmed.substring(0, qIdx) : trimmed;
    const query: string = qIdx >= 0 ? trimmed.substring(qIdx + 1) : '';

    const slashIdx: number = urlNoQuery.indexOf('/', schemeEnd + 3);
    const origin: string = slashIdx >= 0 ? urlNoQuery.substring(0, slashIdx) : urlNoQuery;
    const rawPath: string = slashIdx >= 0 ? urlNoQuery.substring(slashIdx) : '/';
    const host: string = AiModelCapabilitiesResolver.extractNormalizedHost(origin);
    const isLoopback: boolean = SafeAiHttpHelper.isLoopbackHttpUrl(trimmed, allowQueryFn) ||
      AiModelCapabilitiesResolver.isLoopbackHost(host);

    if (query.length > 0 && allowGeminiSseQuery) {
      let cleanRawPath: string = rawPath;
      while (cleanRawPath.length > 1 && cleanRawPath.endsWith('/')) {
        cleanRawPath = cleanRawPath.substring(0, cleanRawPath.length - 1);
      }
      if (!cleanRawPath.toLowerCase().endsWith(':streamgeneratecontent') || query !== 'alt=sse') {
        throw new Error('HTTPS or loopback HTTP endpoint without embedded credentials, unexpected query, or fragment is required.');
      }
    }

    return {
      origin: origin,
      host: host,
      path: rawPath.length > 0 ? rawPath : '/',
      query: query,
      isLoopback: isLoopback
    };
  }

  public static isAllowedAiEndpointUri(rawUrl: string): boolean {
    try {
      AiEndpointResolver.parseAllowedAiUrl(rawUrl, false);
      return true;
    } catch (err) {
      CohavoraLogger.debug(TRANSPORT_LOG_TAG, 'isAllowedAiEndpointUri', CohavoraLogger.formatSafeError(err as Object));
      return false;
    }
  }

  public static validateApiKey(rawKey: string): string {
    const trimmed: string = rawKey.trim();
    if (trimmed.length === 0 || trimmed.length > 4096) {
      throw new Error('Invalid API key format.');
    }
    for (let i: number = 0; i < trimmed.length; i++) {
      const code: number = trimmed.charCodeAt(i);
      if (code < 0x21 || code > 0x7e) {
        throw new Error('Invalid API key format.');
      }
    }
    return trimmed;
  }

  public static validateApiKeyOrBlankOnLoopback(rawKey: string, isLoopback: boolean): string {
    const trimmed: string = rawKey.trim();
    if (trimmed.length === 0) {
      if (!isLoopback) {
        throw new Error('Invalid API key format.');
      }
      return '';
    }
    return AiEndpointResolver.validateApiKey(trimmed);
  }

  public static endsWithVersionSegment(path: string): boolean {
    let clean: string = path;
    while (clean.length > 1 && clean.endsWith('/')) {
      clean = clean.substring(0, clean.length - 1);
    }
    const slash: number = clean.lastIndexOf('/');
    if (slash < 0) {
      return false;
    }
    const last: string = clean.substring(slash + 1).toLowerCase();
    if (last.length < 2 || !last.startsWith('v')) {
      return false;
    }
    let idx: number = 1;
    while (idx < last.length) {
      const c: number = last.charCodeAt(idx);
      if (c < 0x30 || c > 0x39) {
        break;
      }
      idx++;
    }
    if (idx === 1) {
      return false;
    }
    const tail: string = last.substring(idx);
    return tail.length === 0 || tail === 'beta' || tail === 'alpha';
  }

  public static resolveModelsUrl(
    endpoint: string,
    protocol: AiProtocolDialect = AiProtocolDialect.OPENAI_CHAT_SSE
  ): string {
    if (protocol === AiProtocolDialect.GEMINI_SSE) {
      return AiEndpointResolver.resolveGeminiModelsUrl(endpoint);
    }
    const parts: ParsedUrlParts = AiEndpointResolver.resolveNormalizedEndpoint(endpoint, false);
    if (protocol === AiProtocolDialect.ANTHROPIC_MESSAGES_SSE) {
      let path: string;
      if (parts.path.toLowerCase().endsWith('/models')) {
        path = parts.path;
      } else if (AiEndpointResolver.endsWithVersionSegment(parts.path)) {
        path = parts.path === '/' ? '/models' : `${parts.path}/models`;
      } else {
        path = parts.path === '/' ? '/v1/models' : `${parts.path}/v1/models`;
      }
      return `${parts.origin}${path}`;
    }
    const path: string = parts.path.toLowerCase().endsWith('/models')
      ? parts.path
      : (parts.path === '/' ? '/models' : `${parts.path}/models`);
    return `${parts.origin}${path}`;
  }

  public static resolveChatCompletionsUrl(endpoint: string): string {
    const parts: ParsedUrlParts = AiEndpointResolver.resolveNormalizedEndpoint(endpoint, true);
    const path: string = parts.path === '/' ? '/chat/completions' : `${parts.path}/chat/completions`;
    return `${parts.origin}${path}`;
  }

  public static resolveResponsesUrl(endpoint: string): string {
    const parts: ParsedUrlParts = AiEndpointResolver.resolveNormalizedEndpoint(endpoint, true);
    const path: string = parts.path === '/' ? '/responses' : `${parts.path}/responses`;
    return `${parts.origin}${path}`;
  }

  public static resolveAnthropicMessagesUrl(endpoint: string): string {
    const rawParts: ParsedUrlParts = AiEndpointResolver.parseAllowedAiUrl(endpoint, false);
    let trimmedPath: string = rawParts.path;
    while (trimmedPath.length > 1 && trimmedPath.endsWith('/')) {
      trimmedPath = trimmedPath.substring(0, trimmedPath.length - 1);
    }
    if (trimmedPath.toLowerCase().endsWith('/messages')) {
      return `${rawParts.origin}${trimmedPath}`;
    }
    const parts: ParsedUrlParts = AiEndpointResolver.resolveNormalizedEndpoint(endpoint, true);
    const path: string = AiEndpointResolver.endsWithVersionSegment(parts.path)
      ? (parts.path === '/' ? '/messages' : `${parts.path}/messages`)
      : (parts.path === '/' ? '/v1/messages' : `${parts.path}/v1/messages`);
    return `${parts.origin}${path}`;
  }

  public static buildGeminiUrl(endpoint: string, model: string, stream: boolean): string {
    const rawParts: ParsedUrlParts = AiEndpointResolver.parseAllowedAiUrl(endpoint, true);
    let cleanModel: string = model.trim();
    if (cleanModel.toLowerCase().startsWith('models/')) {
      cleanModel = cleanModel.substring(7).trim();
    }
    if (
      cleanModel.length === 0 ||
      cleanModel.length > MAX_MODEL_LEN ||
      cleanModel === '.' ||
      cleanModel === '..' ||
      cleanModel.indexOf('/') >= 0 ||
      cleanModel.indexOf('\\') >= 0 ||
      cleanModel.indexOf('?') >= 0 ||
      cleanModel.indexOf('#') >= 0 ||
      cleanModel.indexOf('%') >= 0
    ) {
      throw new Error('Invalid Gemini model identifier.');
    }
    for (let i: number = 0; i < cleanModel.length; i++) {
      const code: number = cleanModel.charCodeAt(i);
      if (code <= 0x20 || code === 0x7f) {
        throw new Error('Invalid Gemini model identifier.');
      }
    }

    let path: string = rawParts.path;
    while (path.length > 1 && path.endsWith('/')) {
      path = path.substring(0, path.length - 1);
    }
    const lowerPath: string = path.toLowerCase();
    const action: string = stream ? ':streamGenerateContent' : ':generateContent';
    let resolvedPath: string;
    if (lowerPath.endsWith(':streamgeneratecontent') || lowerPath.endsWith(':generatecontent')) {
      const lastSlash: number = path.lastIndexOf('/');
      const prefix: string = lastSlash > 0 ? path.substring(0, lastSlash) : '/v1beta/models';
      resolvedPath = `${prefix}/${cleanModel}${action}`;
    } else if (lowerPath.endsWith('/models')) {
      resolvedPath = `${path}/${cleanModel}${action}`;
    } else if (path === '/') {
      resolvedPath = `/v1beta/models/${cleanModel}${action}`;
    } else {
      resolvedPath = `${path}/models/${cleanModel}${action}`;
    }

    if (!SafeAiHttpHelper.hasSafePath(resolvedPath)) {
      throw new Error('Endpoint URL contains an unsafe path.');
    }
    return stream ? `${rawParts.origin}${resolvedPath}?alt=sse` : `${rawParts.origin}${resolvedPath}`;
  }

  public static resolveAudioTranscriptionsUrl(endpoint: string): string {
    const rawParts: ParsedUrlParts = AiEndpointResolver.parseAllowedAiUrl(endpoint, false);
    let rawPath: string = rawParts.path;
    while (rawPath.length > 1 && rawPath.endsWith('/')) {
      rawPath = rawPath.substring(0, rawPath.length - 1);
    }
    const hostLower: string = rawParts.host;
    const isBigModel: boolean = hostLower === 'bigmodel.cn' || hostLower.endsWith('.bigmodel.cn');
    let rewrittenPath: string = rawPath;
    if (isBigModel && rawPath.toLowerCase().startsWith('/api/coding/paas')) {
      rewrittenPath = '/api/paas' + rawPath.substring('/api/coding/paas'.length);
    } else if (isBigModel && rawPath === '/') {
      rewrittenPath = '/api/paas/v4';
    }
    const normalizedEndpoint: string = `${rawParts.origin}${rewrittenPath}`;
    const lowerRewritten: string = rewrittenPath.toLowerCase();
    const sttSuffixes: Array<string> = ['/audio/transcriptions', '/transcriptions', '/speech-to-text', '/stt'];
    for (let i: number = 0; i < sttSuffixes.length; i++) {
      if (lowerRewritten.endsWith(sttSuffixes[i])) {
        return normalizedEndpoint;
      }
    }
    const resolved: ParsedUrlParts = AiEndpointResolver.resolveNormalizedEndpoint(normalizedEndpoint, true);
    const finalPath: string = resolved.path === '/' ? '/v1/audio/transcriptions' : `${resolved.path}/audio/transcriptions`;
    return `${resolved.origin}${finalPath}`;
  }

  public static resolveEndpointUrl(profile: AiAgentProfile, stream: boolean): string {
    if (profile.protocol === AiProtocolDialect.OPENAI_RESPONSES_SSE) {
      return AiEndpointResolver.resolveResponsesUrl(profile.endpointUrl);
    }
    if (profile.protocol === AiProtocolDialect.ANTHROPIC_MESSAGES_SSE) {
      return AiEndpointResolver.resolveAnthropicMessagesUrl(profile.endpointUrl);
    }
    if (profile.protocol === AiProtocolDialect.GEMINI_SSE) {
      return AiEndpointResolver.buildGeminiUrl(profile.endpointUrl, profile.model, stream);
    }
    return AiEndpointResolver.resolveChatCompletionsUrl(profile.endpointUrl);
  }

  public static extractErrorText(root: Record<string, Object>): string {
    const errVal: Object | undefined = root['error'];
    if (typeof errVal === 'string' && errVal.trim().length > 0) {
      return errVal.trim();
    }
    const errRec: Record<string, Object> | null = JsonFieldReader.asRecord(errVal);
    if (errRec !== null) {
      const m: string = JsonFieldReader.str(errRec, 'message').trim();
      if (m.length > 0) {
        return m;
      }
      const d: string = JsonFieldReader.str(errRec, 'detail').trim();
      if (d.length > 0) {
        return d;
      }
      const c: string = JsonFieldReader.str(errRec, 'code').trim();
      if (c.length > 0) {
        return c;
      }
    }
    const rootMsg: string = JsonFieldReader.str(root, 'message').trim();
    if (rootMsg.length > 0) {
      return rootMsg;
    }
    return JsonFieldReader.str(root, 'detail').trim();
  }

  public static sanitizeErrorMessage(
    raw: string,
    httpStatus: number = 0,
    apiKey: string = ''
  ): string {
    let text: string = raw.trim().slice(0, MAX_ERROR_RAW_CHARS);
    if (apiKey.length >= 4) {
      text = text.split(apiKey).join('[redacted-key]');
    }
    text = text.replace(/(?:sk-|sk_|gsk_|xai-|AIza|sutkn_)[A-Za-z0-9_-]{8,}/g, '[redacted-key]');
    text = SafeLogRedactor.redactText(text).trim();
    if (text.length === 0 && httpStatus > 0) {
      return `Agent API request failed (HTTP ${httpStatus}).`;
    }
    if (text.length === 0) {
      return 'Agent API request failed.';
    }
    return httpStatus > 0 ? `HTTP ${httpStatus}: ${text}` : text;
  }

  private static resolveGeminiModelsUrl(endpoint: string): string {
    const parts: ParsedUrlParts = AiEndpointResolver.parseAllowedAiUrl(endpoint, true);
    let path: string = parts.path;
    while (path.length > 1 && path.endsWith('/')) {
      path = path.substring(0, path.length - 1);
    }
    const lowerPath: string = path.toLowerCase();
    if (lowerPath.endsWith(':streamgeneratecontent') || lowerPath.endsWith(':generatecontent')) {
      const lastSlash: number = path.lastIndexOf('/');
      path = lastSlash > 0 ? path.substring(0, lastSlash) : '/';
    } else {
      for (let i: number = 0; i < ENDPOINT_SUFFIXES.length; i++) {
        const s: string = ENDPOINT_SUFFIXES[i];
        if (lowerPath.endsWith(s)) {
          const stripped: string = path.substring(0, path.length - s.length);
          path = stripped.length > 0 ? stripped : '/';
          break;
        }
      }
    }
    if (!path.toLowerCase().endsWith('/models')) {
      path = path === '/' ? '/v1beta/models' : `${path}/models`;
    }
    if (!SafeAiHttpHelper.hasSafePath(path)) {
      throw new Error('Endpoint URL contains an unsafe path.');
    }
    return `${parts.origin}${path}`;
  }

  private static resolveNormalizedEndpoint(endpoint: string, stripModelsSuffix: boolean): ParsedUrlParts {
    const parts: ParsedUrlParts = AiEndpointResolver.parseAllowedAiUrl(endpoint, false);
    let path: string = parts.path;
    while (path.length > 1 && path.endsWith('/')) {
      path = path.substring(0, path.length - 1);
    }
    const lowerPath: string = path.toLowerCase();
    for (let i: number = 0; i < ENDPOINT_SUFFIXES.length; i++) {
      const s: string = ENDPOINT_SUFFIXES[i];
      if (lowerPath.endsWith(s)) {
        const stripped: string = path.substring(0, path.length - s.length);
        path = stripped.length > 0 ? stripped : '/';
        break;
      }
    }
    if (stripModelsSuffix && path.toLowerCase().endsWith('/models')) {
      const stripped: string = path.substring(0, path.length - '/models'.length);
      path = stripped.length > 0 ? stripped : '/';
    }
    while (path.length > 1 && path.endsWith('/')) {
      path = path.substring(0, path.length - 1);
    }

    const hostLower: string = parts.host;
    if (
      (hostLower === 'groq.com' || hostLower.endsWith('.groq.com')) &&
      (path === '/' || path.toLowerCase() === '/openai')
    ) {
      path = '/openai/v1';
    }

    return {
      origin: parts.origin,
      host: parts.host,
      path: path,
      query: '',
      isLoopback: parts.isLoopback
    };
  }
}

class MutableToolCall {
  public id: string = '';
  public name: string = '';
  public arguments: string = '';
  public thoughtSignature: string = '';
}

class MutableThinkingAcc {
  public type: string = 'thinking';
  public thinking: string = '';
  public signature: string = '';

  constructor(type: string) {
    this.type = type;
  }
}

class SseParseState {
  public readonly toolCalls: Map<number, MutableToolCall> = new Map<number, MutableToolCall>();
  public readonly toolCallOrder: Array<number> = [];
  public readonly thinkingAcc: Map<number, MutableThinkingAcc> = new Map<number, MutableThinkingAcc>();
  public readonly toolCallHasDelta: Set<number> = new Set<number>();

  public entry(index: number): MutableToolCall {
    const existing: MutableToolCall | undefined = this.toolCalls.get(index);
    if (existing !== undefined) {
      return existing;
    }
    const created: MutableToolCall = new MutableToolCall();
    this.toolCalls.set(index, created);
    this.toolCallOrder.push(index);
    return created;
  }

  public getLastToolIndex(): number {
    if (this.toolCallOrder.length === 0) {
      return 0;
    }
    return this.toolCallOrder[this.toolCallOrder.length - 1];
  }

  public getOrCreateThinking(index: number, defaultType: string): MutableThinkingAcc {
    const existing: MutableThinkingAcc | undefined = this.thinkingAcc.get(index);
    if (existing !== undefined) {
      return existing;
    }
    const created: MutableThinkingAcc = new MutableThinkingAcc(defaultType);
    this.thinkingAcc.set(index, created);
    return created;
  }

  public snapshotToolCalls(): Array<StreamToolCall> {
    if (this.toolCallOrder.length === 0) {
      return [];
    }
    const out: Array<StreamToolCall> = [];
    for (let i: number = 0; i < this.toolCallOrder.length; i++) {
      const idx: number = this.toolCallOrder[i];
      const e: MutableToolCall | undefined = this.toolCalls.get(idx);
      if (e === undefined || e.name.trim().length === 0) {
        continue;
      }
      out.push({
        id: e.id.trim().length > 0 ? e.id : `call_${idx}`,
        name: e.name,
        argumentsJson: e.arguments,
        thoughtSignature: e.thoughtSignature
      });
    }
    return out;
  }

  public finalizeToolCalls(): Array<StreamToolCall> {
    if (this.toolCallOrder.length === 0) {
      return [];
    }
    const out: Array<StreamToolCall> = [];
    for (let i: number = 0; i < this.toolCallOrder.length; i++) {
      const idx: number = this.toolCallOrder[i];
      const e: MutableToolCall | undefined = this.toolCalls.get(idx);
      if (e === undefined || e.name.trim().length === 0) {
        continue;
      }
      const cleanId: string = e.id.trim().length > 0 ? e.id.trim() : nextFallbackCallId(idx);
      const cleanArgs: string = e.arguments.trim().length > 0 ? e.arguments : '{}';
      out.push({
        id: cleanId,
        name: e.name,
        argumentsJson: cleanArgs,
        thoughtSignature: e.thoughtSignature
      });
    }
    return out;
  }
}

interface ParsedSseDelta {
  contentDelta: string;
  thinkingDelta: string;
  toolCallsUpdated: boolean;
  thinkingBlocks: Array<ThinkingBlockPayload>;
  finishReason: string;
  isDone: boolean;
  error: string;
}

function emptyParsedDelta(): ParsedSseDelta {
  return {
    contentDelta: '',
    thinkingDelta: '',
    toolCallsUpdated: false,
    thinkingBlocks: [],
    finishReason: '',
    isDone: false,
    error: ''
  };
}

function nextFallbackCallId(index: number): string {
  const rawUuid: string = util.generateRandomUUID(true).split('-').join('');
  return `call_${index + 1}_${rawUuid.slice(0, 8)}`;
}

/**
 * Multi-protocol streaming & non-streaming AI transport supporting:
 * - OpenAI Chat Completions SSE (`OPENAI_CHAT_SSE`)
 * - OpenAI Responses SSE (`OPENAI_RESPONSES_SSE`)
 * - Anthropic Messages SSE (`ANTHROPIC_MESSAGES_SSE`, with signed `thinking` & `redacted_thinking`)
 * - Google Gemini SSE (`GEMINI_SSE`, with schema sanitization & `thoughtSignature` preservation)
 * Plus automatic non-streaming JSON response fallback and LLM/ASR endpoint probing.
 */
export class AiStreamingTransport {
  public static isValidProfileConfig(profile: AiAgentProfile, apiKey: string): boolean {
    const model: string = profile.model.trim();
    if (model.length === 0 || model.length > MAX_MODEL_LEN) {
      return false;
    }
    try {
      const resolvedUrl: string = AiEndpointResolver.resolveEndpointUrl(profile, true);
      if (
        profile.protocol !== AiProtocolDialect.GEMINI_SSE &&
        !AiModelCapabilitiesResolver.isAllowedAiEndpointUri(resolvedUrl)
      ) {
        return false;
      }
      const isLoopback: boolean = AiModelCapabilitiesResolver.isLoopbackHost(
        AiModelCapabilitiesResolver.extractNormalizedHost(resolvedUrl)
      );
      AiEndpointResolver.validateApiKeyOrBlankOnLoopback(apiKey, isLoopback);
      return true;
    } catch (err) {
      CohavoraLogger.debug(TRANSPORT_LOG_TAG, 'isValidProfileConfig', CohavoraLogger.formatSafeError(err as Object));
      return false;
    }
  }

  public static executeStream(
    profile: AiAgentProfile,
    apiKey: string,
    systemPrompt: string,
    turns: Array<TurnPayload>,
    toolsJson: Array<Record<string, Object>> | null,
    onDelta: (delta: StreamDelta) => void,
    onComplete: (msg: StreamCompletedMessage | null, errorMessage: string) => void,
    enableFollowupExtraction: boolean = false,
    disableToolCalls: boolean = false
  ): StreamCancelHandle {
    return AiStreamingTransport.executeInternal(
      profile,
      apiKey,
      systemPrompt,
      turns,
      toolsJson,
      true,
      onDelta,
      onComplete,
      enableFollowupExtraction,
      disableToolCalls
    );
  }

  public static async executeNonStreaming(
    profile: AiAgentProfile,
    apiKey: string,
    systemPrompt: string,
    turns: Array<TurnPayload>,
    toolsJson: Array<Record<string, Object>> | null = null,
    onHandle?: (req: http.HttpRequest | null) => void
  ): Promise<StreamCompletedMessage> {
    const cleanModel: string = profile.model.trim();
    if (cleanModel.length === 0 || cleanModel.length > MAX_MODEL_LEN) {
      throw new Error('Model name is required.');
    }
    const targetUrl: string = AiEndpointResolver.resolveEndpointUrl(profile, false);
    const host: string = AiModelCapabilitiesResolver.extractNormalizedHost(targetUrl);
    const isLoopback: boolean = AiModelCapabilitiesResolver.isLoopbackHost(host);
    const cleanKey: string = AiEndpointResolver.validateApiKeyOrBlankOnLoopback(apiKey, isLoopback);
    const headers: Record<string, string> = AiStreamingTransport.buildHeaders(profile, cleanKey, false);
    const bodyObj: Record<string, Object> = AiStreamingTransport.buildPayload(
      profile,
      cleanModel,
      systemPrompt.trim(),
      turns,
      toolsJson,
      false
    );
    const connectTimeout: number = AiStreamingTransport.clampConnectTimeout(profile.connectTimeoutMs);
    const readTimeout: number = AiStreamingTransport.clampIdleTimeout(profile.idleTimeoutMs);

    const allowQueryFn = profile.protocol === AiProtocolDialect.GEMINI_SSE
      ? (q: string): boolean => q === 'alt=sse'
      : undefined;

    const resp: http.HttpResponse = await SafeAiHttpHelper.request(
      targetUrl,
      {
        method: http.RequestMethod.POST,
        header: headers,
        extraData: JSON.stringify(bodyObj),
        expectDataType: http.HttpDataType.STRING,
        usingCache: false,
        connectTimeout: connectTimeout,
        readTimeout: readTimeout
      },
      true,
      onHandle,
      allowQueryFn
    );

    const rawBody: string = typeof resp.result === 'string'
      ? resp.result
      : JSON.stringify(resp.result);
    if (rawBody.length > MAX_NON_STREAM_BODY_BYTES) {
      throw new Error('Agent response exceeded maximum allowed size.');
    }
    if (resp.responseCode < 200 || resp.responseCode >= 300) {
      const errRec: Record<string, Object> | null = JsonFieldReader.parseRecord(rawBody);
      const jsonErr: string = errRec !== null ? AiEndpointResolver.extractErrorText(errRec) : '';
      const rawDetail: string = jsonErr.length > 0
        ? jsonErr
        : (rawBody.trim().length > 0 ? rawBody.trim().slice(0, 256) : `HTTP ${resp.responseCode}`);
      throw new Error(AiEndpointResolver.sanitizeErrorMessage(rawDetail, resp.responseCode, cleanKey));
    }

    const parsed: StreamCompletedMessage = AiStreamingTransport.parseNonStreamingJsonSync(rawBody, cleanKey);
    return parsed;
  }

  public static async probeConnection(
    profile: AiAgentProfile,
    apiKey: string,
    onHandle?: (req: http.HttpRequest | null) => void
  ): Promise<CopilotProbeResultUi> {
    const startMs: number = Date.now();
    const cleanKey: string = apiKey.trim();
    const cleanModel: string = profile.model.trim();
    if (!AiStreamingTransport.isValidProfileConfig(profile, cleanKey)) {
      return {
        ok: false,
        probing: false,
        statusCode: 0,
        latencyMs: 0,
        message: 'Invalid endpoint URL, model, or API key configuration.',
        detectedDialect: profile.protocol
      };
    }

    try {
      const targetUrl: string = AiEndpointResolver.resolveEndpointUrl(profile, false);
      const host: string = AiModelCapabilitiesResolver.extractNormalizedHost(targetUrl);
      const isLoopback: boolean = AiModelCapabilitiesResolver.isLoopbackHost(host);
      const validatedKey: string = AiEndpointResolver.validateApiKeyOrBlankOnLoopback(cleanKey, isLoopback);
      const headers: Record<string, string> = AiStreamingTransport.buildHeaders(profile, validatedKey, false);
      const probeTurn: TurnPayload = {
        role: TurnRole.USER,
        content: 'Reply with OK.'
      };
      const payload: Record<string, Object> = AiStreamingTransport.buildPayload(
        profile,
        cleanModel,
        '',
        [probeTurn],
        null,
        false
      );

      const allowQueryFn = profile.protocol === AiProtocolDialect.GEMINI_SSE
        ? (q: string): boolean => q === 'alt=sse'
        : undefined;

      const resp: http.HttpResponse = await SafeAiHttpHelper.request(
        targetUrl,
        {
          method: http.RequestMethod.POST,
          header: headers,
          extraData: JSON.stringify(payload),
          expectDataType: http.HttpDataType.STRING,
          usingCache: false,
          connectTimeout: AiStreamingTransport.clampConnectTimeout(profile.connectTimeoutMs),
          readTimeout: AiStreamingTransport.clampIdleTimeout(profile.idleTimeoutMs)
        },
        true,
        onHandle,
        allowQueryFn
      );
      const latencyMs: number = Math.max(1, Date.now() - startMs);
      const rawBody: string = typeof resp.result === 'string'
        ? resp.result
        : JSON.stringify(resp.result);

      if (resp.responseCode < 200 || resp.responseCode >= 300) {
        const errRec: Record<string, Object> | null = JsonFieldReader.parseRecord(rawBody);
        const jsonErr: string = errRec !== null ? AiEndpointResolver.extractErrorText(errRec) : '';
        const rawDetail: string = jsonErr.length > 0
          ? jsonErr
          : (rawBody.trim().length > 0 ? rawBody.trim().slice(0, 256) : `HTTP ${resp.responseCode}`);
        return {
          ok: false,
          probing: false,
          statusCode: resp.responseCode,
          latencyMs: latencyMs,
          message: AiEndpointResolver.sanitizeErrorMessage(rawDetail, resp.responseCode, validatedKey),
          detectedDialect: profile.protocol
        };
      }

      if (rawBody.length > MAX_NON_STREAM_BODY_BYTES) {
        return {
          ok: false,
          probing: false,
          statusCode: resp.responseCode,
          latencyMs: latencyMs,
          message: 'Agent response exceeded maximum allowed size.',
          detectedDialect: profile.protocol
        };
      }

      const trimmed: string = rawBody.trim();
      if (trimmed.startsWith('{')) {
        const root: Record<string, Object> | null = JsonFieldReader.parseRecord(trimmed);
        if (root === null) {
          return {
            ok: false,
            probing: false,
            statusCode: resp.responseCode,
            latencyMs: latencyMs,
            message: 'Invalid JSON response from agent endpoint.',
            detectedDialect: profile.protocol
          };
        }
        const errVal: Object | undefined = root['error'];
        if (errVal !== undefined && errVal !== null && errVal !== false) {
          return {
            ok: false,
            probing: false,
            statusCode: resp.responseCode,
            latencyMs: latencyMs,
            message: AiEndpointResolver.sanitizeErrorMessage(
              AiEndpointResolver.extractErrorText(root),
              resp.responseCode,
              validatedKey
            ),
            detectedDialect: profile.protocol
          };
        }
      }

      return {
        ok: true,
        probing: false,
        statusCode: resp.responseCode,
        latencyMs: latencyMs,
        message: `${cleanModel} (${latencyMs} ms)`,
        detectedDialect: profile.protocol
      };
    } catch (err) {
      const latencyMs: number = Math.max(1, Date.now() - startMs);
      const rawErr: string = err instanceof Error ? err.message : String(err);
      return {
        ok: false,
        probing: false,
        statusCode: 0,
        latencyMs: latencyMs,
        message: AiEndpointResolver.sanitizeErrorMessage(rawErr, 0, cleanKey),
        detectedDialect: profile.protocol
      };
    }
  }

  public static async probeTranscriptionEndpoint(
    endpointUrl: string,
    model: string,
    apiKey: string,
    headers: Record<string, string> = {},
    connectTimeoutMs: number = 10000,
    idleTimeoutMs: number = 60000,
    onHandle?: (req: http.HttpRequest | null) => void,
    languageTag: string = 'zh-CN',
    usedCustomEndpoint: boolean = false,
    allowCleartextHttp: boolean = false,
    onCancelRegister?: (cancelFn: () => void) => void
  ): Promise<CopilotProbeResultUi> {
    return VoiceSpeechSupport.probeTranscriptionEndpoint({
      endpoint: endpointUrl,
      apiKey: apiKey,
      model: model,
      languageTag: languageTag,
      usedCustomEndpoint: usedCustomEndpoint,
      allowCleartextHttp: allowCleartextHttp,
      customHeaders: headers,
      connectTimeoutMs: connectTimeoutMs,
      idleTimeoutMs: idleTimeoutMs,
      onHandle: onHandle,
      onCancelRegister: onCancelRegister
    });
  }

  public static buildProbeSineWaveWav(): ArrayBuffer {
    const sampleRate: number = 16000;
    const channels: number = 1;
    const sampleCount: number = 8000; // 0.5 seconds
    const pcmBytes: number = sampleCount * 2;
    const buf: ArrayBuffer = new ArrayBuffer(44 + pcmBytes);
    const view: DataView = new DataView(buf);

    AiStreamingTransport.writeAscii(view, 0, 'RIFF');
    view.setUint32(4, 36 + pcmBytes, true);
    AiStreamingTransport.writeAscii(view, 8, 'WAVEfmt ');
    view.setUint32(16, 16, true);
    view.setUint16(20, 1, true);
    view.setUint16(22, channels, true);
    view.setUint32(24, sampleRate, true);
    view.setUint32(28, sampleRate * channels * 2, true);
    view.setUint16(32, channels * 2, true);
    view.setUint16(34, 16, true);
    AiStreamingTransport.writeAscii(view, 36, 'data');
    view.setUint32(40, pcmBytes, true);

    const freq: number = 440.0;
    const amp: number = 0.25 * 32767.0;
    for (let i: number = 0; i < sampleCount; i++) {
      const sample: number = Math.round(amp * Math.sin((2.0 * Math.PI * freq * i) / sampleRate));
      view.setInt16(44 + i * 2, sample, true);
    }
    return buf;
  }

  private static writeAscii(view: DataView, offset: number, text: string): void {
    for (let i: number = 0; i < text.length; i++) {
      view.setUint8(offset + i, text.charCodeAt(i));
    }
  }

  private static executeInternal(
    profile: AiAgentProfile,
    apiKey: string,
    systemPrompt: string,
    turns: Array<TurnPayload>,
    toolsJson: Array<Record<string, Object>> | null,
    stream: boolean,
    onDelta: (delta: StreamDelta) => void,
    onComplete: (msg: StreamCompletedMessage | null, errorMessage: string) => void,
    enableFollowupExtraction: boolean = false,
    disableToolCalls: boolean = false
  ): StreamCancelHandle {
    const cleanModel: string = profile.model.trim();
    const rawKey: string = apiKey.trim();
    if (cleanModel.length === 0 || cleanModel.length > MAX_MODEL_LEN) {
      onComplete(null, 'Model name is required.');
      return { cancel: (): void => {} };
    }

    let targetUrl: string = '';
    let cleanKey: string = '';
    let headers: Record<string, string> = {};
    let bodyObj: Record<string, Object> = {};
    try {
      targetUrl = AiEndpointResolver.resolveEndpointUrl(profile, stream);
      const host: string = AiModelCapabilitiesResolver.extractNormalizedHost(targetUrl);
      const isLoopback: boolean = AiModelCapabilitiesResolver.isLoopbackHost(host);
      cleanKey = AiEndpointResolver.validateApiKeyOrBlankOnLoopback(rawKey, isLoopback);
      headers = AiStreamingTransport.buildHeaders(profile, cleanKey, stream);
      bodyObj = AiStreamingTransport.buildPayload(
        profile,
        cleanModel,
        systemPrompt.trim(),
        turns,
        toolsJson,
        stream,
        disableToolCalls
      );
    } catch (err) {
      const msg: string = err instanceof Error ? err.message : 'Failed to build AI request.';
      onComplete(null, AiEndpointResolver.sanitizeErrorMessage(msg, 0, rawKey));
      return { cancel: (): void => {} };
    }

    let cancelledByCaller: boolean = false;
    let settled: boolean = false;
    let activeReq: http.HttpRequest | null = null;
    const followupFilterHandle: Object | null = enableFollowupExtraction
      ? BusinessNativeBridge.followupFilterCreate()
      : null;
    let followupFilterDestroyed: boolean = false;
    let followupFlushed: boolean = false;
    let followupStatus: number = 0;
    let followupRawJson: string = '';

    const destroyFollowupFilter = (): void => {
      if (followupFilterHandle !== null && !followupFilterDestroyed) {
        followupFilterDestroyed = true;
        BusinessNativeBridge.followupFilterDestroy(followupFilterHandle);
      }
    };

    const flushFollowupFilterOnce = (): string => {
      if (followupFilterHandle === null || followupFlushed) {
        return '';
      }
      followupFlushed = true;
      const flushStr: string = BusinessNativeBridge.followupFilterFlushJson(followupFilterHandle);
      const rec: Record<string, Object> | null = JsonFieldReader.parseRecord(flushStr);
      followupStatus = rec !== null ? JsonFieldReader.num(rec, 'status', 0) : 0;
      followupRawJson = rec !== null ? JsonFieldReader.str(rec, 'rawJson', '') : '';
      return rec !== null ? JsonFieldReader.str(rec, 'cleanTail', '') : '';
    };

    const finishSuccess = (msg: StreamCompletedMessage): void => {
      destroyFollowupFilter();
      if (!settled) {
        settled = true;
        onComplete(msg, '');
      }
    };

    const finishFailure = (errMsg: string): void => {
      destroyFollowupFilter();
      if (!settled) {
        settled = true;
        onComplete(null, errMsg);
      }
    };

    const cancelFn = (): void => {
      cancelledByCaller = true;
      if (activeReq !== null) {
        try {
          activeReq.destroy();
        } catch (err) {
          CohavoraLogger.debug(TRANSPORT_LOG_TAG, 'executeStream.cancelDestroy', CohavoraLogger.formatSafeError(err as Object));
        }
        activeReq = null;
      }
    };

    const state: SseParseState = new SseParseState();
    const thinkFilter: ThinkTagStreamFilter = new ThinkTagStreamFilter();
    let contentOut: string = '';
    let thinkingOut: string = '';
    const thinkingBlocksOut: Array<ThinkingBlockPayload> = [];
    let finishReason: string = '';
    let currentEvent: string = '';
    let dataLines: Array<string> = [];
    let dataBytes: number = 0;
    let headerStatusCode: number = 0;
    let isExplicitJson: boolean = false;
    let firstNonWsChecked: boolean = false;
    let readingJsonFallback: boolean = false;
    const jsonFallbackParts: Array<string> = [];
    let jsonFallbackBytes: number = 0;
    let errorHeadBuf: string = '';
    let lineTail: string = '';
    let streamDone: boolean = false;
    let abortedReason: string = '';

    const abortRequest = (reason: string): void => {
      if (abortedReason.length === 0) {
        abortedReason = reason;
      }
      if (activeReq !== null) {
        try {
          activeReq.destroy();
        } catch (err) {
          CohavoraLogger.debug(TRANSPORT_LOG_TAG, 'executeStream.abortDestroy', CohavoraLogger.formatSafeError(err as Object));
        }
      }
    };

    const emitFiltered = (
      rawContent: string,
      rawThinking: string,
      tools: Array<StreamToolCall>,
      blocks: Array<ThinkingBlockPayload>,
      reason: string,
      isDone: boolean
    ): void => {
      let cDelta: string = rawContent;
      let tDelta: string = rawThinking;
      if (tDelta.length === 0 && cDelta.length > 0) {
        const filtered: ThinkFilterOutput = thinkFilter.feed(cDelta);
        cDelta = filtered.content;
        tDelta = filtered.thinking;
      }
      if (isDone) {
        const flushed: ThinkFilterOutput = thinkFilter.flush();
        if (flushed.content.length > 0) {
          cDelta += flushed.content;
        }
        if (flushed.thinking.length > 0) {
          tDelta += flushed.thinking;
        }
      }
      if (followupFilterHandle !== null && !followupFilterDestroyed) {
        if (cDelta.length > 0) {
          cDelta = BusinessNativeBridge.followupFilterFeed(followupFilterHandle, cDelta);
        }
        if (isDone) {
          const tail: string = flushFollowupFilterOnce();
          if (tail.length > 0) {
            cDelta += tail;
          }
        }
      }
      if (cDelta.length > 0) {
        contentOut += cDelta;
      }
      if (tDelta.length > 0) {
        thinkingOut += tDelta;
      }
      for (let i: number = 0; i < blocks.length; i++) {
        thinkingBlocksOut.push(blocks[i]);
      }
      if (reason.length > 0) {
        finishReason = reason;
      }
      if (
        cDelta.length > 0 ||
        tDelta.length > 0 ||
        tools.length > 0 ||
        blocks.length > 0 ||
        reason.length > 0 ||
        isDone
      ) {
        onDelta({
          contentDelta: cDelta,
          thinkingDelta: tDelta,
          toolCalls: tools,
          thinkingBlocks: blocks,
          finishReason: reason,
          isDone: isDone
        });
      }
    };

    const dispatchBufferedEvent = (): boolean => {
      if (dataLines.length === 0) {
        currentEvent = '';
        dataBytes = 0;
        return true;
      }
      const evName: string = currentEvent;
      const evData: string = dataLines.join('\n');
      currentEvent = '';
      dataLines = [];
      dataBytes = 0;

      const trimmed: string = evData.trim();
      if (trimmed.length === 0) {
        return true;
      }
      if (trimmed === '[DONE]') {
        const finalTools: Array<StreamToolCall> = state.snapshotToolCalls();
        emitFiltered('', '', finalTools, [], finishReason, true);
        streamDone = true;
        return false;
      }

      const obj: Record<string, Object> | null = JsonFieldReader.parseRecord(trimmed);
      if (obj === null) {
        return true;
      }

      const errVal: Object | undefined = obj['error'];
      if (errVal !== undefined && errVal !== null && errVal !== false) {
        const rawErr: string = AiEndpointResolver.extractErrorText(obj);
        abortRequest(AiEndpointResolver.sanitizeErrorMessage(rawErr, 0, cleanKey));
        return false;
      }

      const objType: string = JsonFieldReader.str(obj, 'type');
      const effectiveProtocol: AiProtocolDialect =
        profile.protocol !== AiProtocolDialect.OPENAI_RESPONSES_SSE &&
        (evName.startsWith('response.') || objType.startsWith('response.'))
          ? AiProtocolDialect.OPENAI_RESPONSES_SSE
          : profile.protocol;

      let parsed: ParsedSseDelta;
      if (effectiveProtocol === AiProtocolDialect.OPENAI_RESPONSES_SSE) {
        parsed = AiStreamingTransport.parseOpenAiResponsesDelta(evName, obj, state, cleanKey);
      } else if (effectiveProtocol === AiProtocolDialect.ANTHROPIC_MESSAGES_SSE) {
        parsed = AiStreamingTransport.parseAnthropicDelta(evName, obj, state, cleanKey);
      } else if (effectiveProtocol === AiProtocolDialect.GEMINI_SSE) {
        parsed = AiStreamingTransport.parseGeminiDelta(obj, state, cleanKey);
      } else {
        parsed = AiStreamingTransport.parseOpenAiChatDelta(obj, state);
      }

      if (parsed.error.length > 0) {
        abortRequest(parsed.error);
        return false;
      }

      const toolsSnapshot: Array<StreamToolCall> =
        parsed.toolCallsUpdated ||
        parsed.isDone ||
        parsed.finishReason === 'tool_calls' ||
        parsed.finishReason === 'tool_use'
          ? state.snapshotToolCalls()
          : [];

      emitFiltered(
        parsed.contentDelta,
        parsed.thinkingDelta,
        toolsSnapshot,
        parsed.thinkingBlocks,
        parsed.finishReason,
        parsed.isDone
      );
      if (parsed.isDone) {
        streamDone = true;
      }
      return !parsed.isDone;
    };

    const processLine = (rawLine: string): boolean => {
      let line: string = rawLine;
      if (line.endsWith('\r')) {
        line = line.substring(0, line.length - 1);
      }
      if (line.length === 0) {
        return dispatchBufferedEvent();
      }
      if (line.startsWith(':')) {
        return true;
      }
      const colon: number = line.indexOf(':');
      const field: string = colon >= 0 ? line.substring(0, colon) : line;
      let value: string = colon >= 0 ? line.substring(colon + 1) : '';
      if (value.startsWith(' ')) {
        value = value.substring(1);
      }
      if (field === 'data') {
        if (dataBytes + value.length + 1 > MAX_SSE_EVENT_BYTES) {
          abortRequest('SSE event payload exceeded maximum allowed size.');
          return false;
        }
        dataLines.push(value);
        dataBytes += value.length + 1;
      } else if (field === 'event') {
        currentEvent = value;
      }
      return true;
    };

    const allowQueryFn = profile.protocol === AiProtocolDialect.GEMINI_SSE
      ? (q: string): boolean => q === 'alt=sse'
      : undefined;

    SafeAiHttpHelper.requestStream(
      targetUrl,
      {
        method: http.RequestMethod.POST,
        header: headers,
        extraData: JSON.stringify(bodyObj),
        expectDataType: http.HttpDataType.STRING,
        usingCache: false,
        connectTimeout: AiStreamingTransport.clampConnectTimeout(profile.connectTimeoutMs),
        readTimeout: AiStreamingTransport.clampIdleTimeout(profile.idleTimeoutMs)
      },
      (chunk: string): void => {
        if (cancelledByCaller || abortedReason.length > 0 || streamDone) {
          return;
        }
        if (errorHeadBuf.length < MAX_ERROR_BODY_BYTES) {
          const remain: number = MAX_ERROR_BODY_BYTES - errorHeadBuf.length;
          errorHeadBuf += chunk.length <= remain ? chunk : chunk.slice(0, remain);
        }
        if (headerStatusCode >= 400) {
          return;
        }

        if (!firstNonWsChecked && !isExplicitJson) {
          let checkStr: string = lineTail + chunk;
          if (checkStr.startsWith('\uFEFF')) {
            checkStr = checkStr.substring(1);
          }
          const trimmedLead: string = checkStr.trimStart();
          if (trimmedLead.length > 0) {
            firstNonWsChecked = true;
            if (trimmedLead.startsWith('{')) {
              readingJsonFallback = true;
              lineTail = '';
              if (checkStr.length > MAX_NON_STREAM_BODY_BYTES) {
                abortRequest('Agent response exceeded maximum allowed size.');
                return;
              }
              jsonFallbackParts.push(checkStr);
              jsonFallbackBytes += checkStr.length;
              return;
            }
          }
        }

        if (isExplicitJson || readingJsonFallback) {
          if (jsonFallbackBytes + chunk.length > MAX_NON_STREAM_BODY_BYTES) {
            abortRequest('Agent response exceeded maximum allowed size.');
            return;
          }
          jsonFallbackParts.push(chunk);
          jsonFallbackBytes += chunk.length;
          return;
        }

        const combined: string = lineTail + chunk;
        const lines: Array<string> = combined.split('\n');
        lineTail = lines[lines.length - 1];
        for (let i: number = 0; i < lines.length - 1; i++) {
          if (!processLine(lines[i])) {
            break;
          }
        }
        if (streamDone && abortedReason.length === 0) {
          const finalTools: Array<StreamToolCall> = state.finalizeToolCalls();
          finishSuccess({
            content: contentOut,
            thinking: thinkingOut,
            toolCalls: finalTools,
            thinkingBlocks: thinkingBlocksOut,
            finishReason: finishReason,
            followupFiltered: followupFilterHandle !== null,
            followupParseStatus: followupStatus,
            followupRawJson: followupRawJson
          });
          if (activeReq !== null) {
            try {
              activeReq.destroy();
            } catch (err) {
              CohavoraLogger.debug(TRANSPORT_LOG_TAG, 'executeStream.doneDestroy', CohavoraLogger.formatSafeError(err as Object));
            }
          }
        }
      },
      true,
      (req: http.HttpRequest | null): void => {
        activeReq = req;
        if (cancelledByCaller && req !== null) {
          try {
            req.destroy();
          } catch (err) {
            CohavoraLogger.debug(TRANSPORT_LOG_TAG, 'executeStream.earlyCancelDestroy', CohavoraLogger.formatSafeError(err as Object));
          }
        }
      },
      (statusCode: number, respHeaders: Record<string, Object>): void => {
        if (statusCode > 0) {
          headerStatusCode = statusCode;
        }
        const ct: string = AiStreamingTransport.findHeaderIgnoreCase(respHeaders, 'content-type').toLowerCase();
        if (ct.indexOf('application/json') >= 0 && ct.indexOf('text/event-stream') < 0) {
          isExplicitJson = true;
        }
      },
      allowQueryFn
    ).then((finalStatusCode: number): void => {
      if (cancelledByCaller) {
        finishFailure('Request cancelled.');
        return;
      }
      if (abortedReason.length > 0) {
        finishFailure(abortedReason);
        return;
      }
      if (finalStatusCode < 200 || finalStatusCode >= 300) {
        const bodyText: string = errorHeadBuf.length > 0 ? errorHeadBuf : jsonFallbackParts.join('');
        const errRec: Record<string, Object> | null = JsonFieldReader.parseRecord(bodyText);
        const jsonErr: string = errRec !== null ? AiEndpointResolver.extractErrorText(errRec) : '';
        const rawDetail: string = jsonErr.length > 0
          ? jsonErr
          : (bodyText.trim().length > 0 ? bodyText.trim().slice(0, 256) : `HTTP ${finalStatusCode}`);
        finishFailure(AiEndpointResolver.sanitizeErrorMessage(rawDetail, finalStatusCode, cleanKey));
        return;
      }

      if (isExplicitJson || readingJsonFallback) {
        const fullPayload: string = jsonFallbackParts.join('');
        try {
          const msg: StreamCompletedMessage = AiStreamingTransport.parseNonStreamingJsonSync(fullPayload, cleanKey);
          if (followupFilterHandle !== null && !followupFilterDestroyed) {
            const cleaned: string = msg.content.length > 0
              ? BusinessNativeBridge.followupFilterFeed(followupFilterHandle, msg.content)
              : '';
            const tail: string = flushFollowupFilterOnce();
            msg.content = cleaned + tail;
            msg.followupFiltered = true;
            msg.followupParseStatus = followupStatus;
            msg.followupRawJson = followupRawJson;
          }
          if (msg.content.length > 0 || msg.thinking.length > 0 || msg.toolCalls.length > 0) {
            onDelta({
              contentDelta: msg.content,
              thinkingDelta: msg.thinking,
              toolCalls: msg.toolCalls,
              thinkingBlocks: msg.thinkingBlocks,
              finishReason: msg.finishReason,
              isDone: true
            });
          }
          finishSuccess(msg);
        } catch (err) {
          const errMsg: string = err instanceof Error ? err.message : 'Invalid JSON response from agent endpoint.';
          finishFailure(AiEndpointResolver.sanitizeErrorMessage(errMsg, 0, cleanKey));
        }
        return;
      }

      if (!streamDone && lineTail.length > 0) {
        processLine(lineTail);
        lineTail = '';
      }
      if (!streamDone && dataLines.length > 0) {
        dispatchBufferedEvent();
      }
      if (!streamDone) {
        const flushed: ThinkFilterOutput = thinkFilter.flush();
        let tailContent: string = flushed.content;
        if (followupFilterHandle !== null && !followupFilterDestroyed) {
          if (tailContent.length > 0) {
            tailContent = BusinessNativeBridge.followupFilterFeed(followupFilterHandle, tailContent);
          }
          const fTail: string = flushFollowupFilterOnce();
          if (fTail.length > 0) {
            tailContent += fTail;
          }
        }
        if (tailContent.length > 0 || flushed.thinking.length > 0) {
          if (tailContent.length > 0) {
            contentOut += tailContent;
          }
          if (flushed.thinking.length > 0) {
            thinkingOut += flushed.thinking;
          }
          onDelta({
            contentDelta: tailContent,
            thinkingDelta: flushed.thinking,
            toolCalls: state.snapshotToolCalls(),
            thinkingBlocks: [],
            finishReason: finishReason,
            isDone: true
          });
        }
      }
      if (followupFilterHandle !== null && !followupFlushed) {
        const fTail: string = flushFollowupFilterOnce();
        if (fTail.length > 0) {
          contentOut += fTail;
          onDelta({
            contentDelta: fTail,
            thinkingDelta: '',
            toolCalls: state.snapshotToolCalls(),
            thinkingBlocks: [],
            finishReason: finishReason,
            isDone: true
          });
        }
      }

      if (abortedReason.length > 0) {
        finishFailure(abortedReason);
        return;
      }

      const finalTools: Array<StreamToolCall> = state.finalizeToolCalls();
      finishSuccess({
        content: contentOut,
        thinking: thinkingOut,
        toolCalls: finalTools,
        thinkingBlocks: thinkingBlocksOut,
        finishReason: finishReason,
        followupFiltered: followupFilterHandle !== null,
        followupParseStatus: followupStatus,
        followupRawJson: followupRawJson
      });
    }).catch((err: Object): void => {
      if (cancelledByCaller) {
        finishFailure('Request cancelled.');
        return;
      }
      if (abortedReason.length > 0) {
        finishFailure(abortedReason);
        return;
      }
      if (streamDone) {
        const finalTools: Array<StreamToolCall> = state.finalizeToolCalls();
        finishSuccess({
          content: contentOut,
          thinking: thinkingOut,
          toolCalls: finalTools,
          thinkingBlocks: thinkingBlocksOut,
          finishReason: finishReason
        });
        return;
      }
      const rawErr: string = err instanceof Error ? err.message : String(err);
      finishFailure(AiEndpointResolver.sanitizeErrorMessage(rawErr, 0, cleanKey));
    });

    return { cancel: cancelFn };
  }

  private static buildHeaders(
    profile: AiAgentProfile,
    cleanKey: string,
    stream: boolean
  ): Record<string, string> {
    const headers: Record<string, string> = {};
    headers['Content-Type'] = 'application/json; charset=utf-8';
    headers['Accept'] = stream
      ? 'text/event-stream, application/json'
      : 'application/json, text/event-stream';
    headers['Cache-Control'] = 'no-cache';

    const flags: AppliedCustomHeaderFlags =
      AiModelCapabilitiesResolver.applyValidatedCustomHeaders(headers, profile.customHeaders);

    if (
      profile.protocol === AiProtocolDialect.OPENAI_CHAT_SSE ||
      profile.protocol === AiProtocolDialect.OPENAI_RESPONSES_SSE
    ) {
      if (!flags.hasAuthorization && cleanKey.length > 0) {
        headers['Authorization'] = `Bearer ${cleanKey}`;
      }
    } else if (profile.protocol === AiProtocolDialect.ANTHROPIC_MESSAGES_SSE) {
      if (!flags.hasAnthropicVersion) {
        headers['anthropic-version'] = ANTHROPIC_API_VERSION;
      }
      if (!flags.hasXApiKey && !flags.hasAuthorization && cleanKey.length > 0) {
        headers['x-api-key'] = cleanKey;
      }
    } else if (profile.protocol === AiProtocolDialect.GEMINI_SSE) {
      if (!flags.hasXGoogApiKey && !flags.hasAuthorization && cleanKey.length > 0) {
        headers['x-goog-api-key'] = cleanKey;
      }
    }
    return headers;
  }

  private static buildPayload(
    profile: AiAgentProfile,
    model: string,
    systemPrompt: string,
    turns: Array<TurnPayload>,
    toolsJson: Array<Record<string, Object>> | null,
    stream: boolean,
    disableToolCalls: boolean = false
  ): Record<string, Object> {
    if (profile.protocol === AiProtocolDialect.OPENAI_RESPONSES_SSE) {
      return AiStreamingTransport.buildOpenAiResponsesPayload(
        profile,
        model,
        systemPrompt,
        turns,
        toolsJson,
        stream
      );
    }
    if (profile.protocol === AiProtocolDialect.ANTHROPIC_MESSAGES_SSE) {
      return AiStreamingTransport.buildAnthropicMessagesPayload(
        profile,
        model,
        systemPrompt,
        turns,
        toolsJson,
        stream,
        disableToolCalls
      );
    }
    if (profile.protocol === AiProtocolDialect.GEMINI_SSE) {
      return AiStreamingTransport.buildGeminiPayload(
        profile,
        model,
        systemPrompt,
        turns,
        toolsJson
      );
    }
    return AiStreamingTransport.buildOpenAiChatPayload(
      profile,
      model,
      systemPrompt,
      turns,
      toolsJson,
      stream
    );
  }

  private static buildOpenAiChatPayload(
    profile: AiAgentProfile,
    model: string,
    systemPrompt: string,
    turns: Array<TurnPayload>,
    toolsJson: Array<Record<string, Object>> | null,
    stream: boolean
  ): Record<string, Object> {
    const messages: Array<Record<string, Object | null>> = [];
    if (systemPrompt.length > 0) {
      const sysMsg: Record<string, Object | null> = {};
      sysMsg['role'] = 'system';
      sysMsg['content'] = systemPrompt;
      messages.push(sysMsg);
    }

    for (let i: number = 0; i < turns.length; i++) {
      const turn: TurnPayload = turns[i];
      if (turn.role === TurnRole.TOOL) {
        const callId: string = (turn.toolCallId ?? '').trim();
        if (callId.length === 0) {
          continue;
        }
        const toolMsg: Record<string, Object | null> = {};
        toolMsg['role'] = 'tool';
        toolMsg['tool_call_id'] = callId;
        toolMsg['content'] = turn.content;
        messages.push(toolMsg);
      } else if (turn.role === TurnRole.ASSISTANT) {
        const tCalls: Array<StreamToolCall> = turn.toolCalls ?? [];
        if (tCalls.length > 0) {
          const tcArr: Array<Record<string, Object>> = [];
          for (let t: number = 0; t < tCalls.length; t++) {
            const tc: StreamToolCall = tCalls[t];
            const fnObj: Record<string, Object> = {};
            fnObj['name'] = tc.name;
            fnObj['arguments'] = tc.argumentsJson.trim().length > 0 ? tc.argumentsJson : '{}';
            const tcObj: Record<string, Object> = {};
            tcObj['id'] = tc.id;
            tcObj['type'] = 'function';
            tcObj['function'] = fnObj;
            tcArr.push(tcObj);
          }
          const assistantMsg: Record<string, Object | null> = {};
          assistantMsg['role'] = 'assistant';
          assistantMsg['content'] = turn.content.trim().length === 0 ? null : turn.content;
          assistantMsg['tool_calls'] = tcArr;
          messages.push(assistantMsg);
        } else if (turn.content.trim().length > 0) {
          const assistantMsg: Record<string, Object | null> = {};
          assistantMsg['role'] = 'assistant';
          assistantMsg['content'] = turn.content;
          messages.push(assistantMsg);
        }
      } else if (turn.role === TurnRole.USER) {
        const validImages: Array<CopilotImageAttachment> = AiStreamingTransport.filterValidImages(turn.images);
        if (validImages.length === 0) {
          if (turn.content.trim().length > 0) {
            const userMsg: Record<string, Object | null> = {};
            userMsg['role'] = 'user';
            userMsg['content'] = turn.content;
            messages.push(userMsg);
          }
        } else {
          const parts: Array<Record<string, Object>> = [];
          if (turn.content.trim().length > 0) {
            const txtPart: Record<string, Object> = {};
            txtPart['type'] = 'text';
            txtPart['text'] = turn.content;
            parts.push(txtPart);
          }
          for (let imgIdx: number = 0; imgIdx < validImages.length; imgIdx++) {
            const img: CopilotImageAttachment = validImages[imgIdx];
            const imageUrlObj: Record<string, Object> = {};
            imageUrlObj['url'] = copilotImageToDataUrl(img);
            imageUrlObj['detail'] = 'auto';
            const imgPart: Record<string, Object> = {};
            imgPart['type'] = 'image_url';
            imgPart['image_url'] = imageUrlObj;
            parts.push(imgPart);
          }
          const userMsg: Record<string, Object | null> = {};
          userMsg['role'] = 'user';
          userMsg['content'] = parts;
          messages.push(userMsg);
        }
      }
    }

    const body: Record<string, Object> = {};
    body['model'] = model;
    body['stream'] = stream;
    body['temperature'] = AiStreamingTransport.clampNumber(profile.temperature, 0.0, 2.0);
    body['messages'] = messages;
    if (profile.reasoningEffort !== AiReasoningEffort.DEFAULT) {
      body['reasoning_effort'] = profile.reasoningEffort;
    }
    if (toolsJson !== null && toolsJson.length > 0) {
      body['tools'] = toolsJson;
      body['tool_choice'] = 'auto';
    }
    return body;
  }

  private static buildOpenAiResponsesPayload(
    profile: AiAgentProfile,
    model: string,
    systemPrompt: string,
    turns: Array<TurnPayload>,
    toolsJson: Array<Record<string, Object>> | null,
    stream: boolean
  ): Record<string, Object> {
    const input: Array<Record<string, Object>> = [];
    for (let i: number = 0; i < turns.length; i++) {
      const turn: TurnPayload = turns[i];
      if (turn.role === TurnRole.TOOL) {
        const callId: string = (turn.toolCallId ?? '').trim();
        if (callId.length === 0) {
          continue;
        }
        const outItem: Record<string, Object> = {};
        outItem['type'] = 'function_call_output';
        outItem['call_id'] = callId;
        outItem['output'] = turn.content;
        input.push(outItem);
      } else if (turn.role === TurnRole.ASSISTANT) {
        if (turn.content.trim().length > 0) {
          const msgItem: Record<string, Object> = {};
          msgItem['role'] = 'assistant';
          msgItem['content'] = turn.content;
          input.push(msgItem);
        }
        const tCalls: Array<StreamToolCall> = turn.toolCalls ?? [];
        for (let t: number = 0; t < tCalls.length; t++) {
          const tc: StreamToolCall = tCalls[t];
          if (tc.id.trim().length === 0 || tc.name.trim().length === 0) {
            continue;
          }
          const fcItem: Record<string, Object> = {};
          fcItem['type'] = 'function_call';
          fcItem['call_id'] = tc.id;
          fcItem['name'] = tc.name;
          fcItem['arguments'] = tc.argumentsJson.trim().length > 0 ? tc.argumentsJson : '{}';
          input.push(fcItem);
        }
      } else if (turn.role === TurnRole.USER) {
        const validImages: Array<CopilotImageAttachment> = AiStreamingTransport.filterValidImages(turn.images);
        if (validImages.length === 0) {
          if (turn.content.trim().length > 0) {
            const userItem: Record<string, Object> = {};
            userItem['role'] = 'user';
            userItem['content'] = turn.content;
            input.push(userItem);
          }
        } else {
          const parts: Array<Record<string, Object>> = [];
          if (turn.content.trim().length > 0) {
            const txtPart: Record<string, Object> = {};
            txtPart['type'] = 'input_text';
            txtPart['text'] = turn.content;
            parts.push(txtPart);
          }
          for (let imgIdx: number = 0; imgIdx < validImages.length; imgIdx++) {
            const img: CopilotImageAttachment = validImages[imgIdx];
            const imgPart: Record<string, Object> = {};
            imgPart['type'] = 'input_image';
            imgPart['image_url'] = copilotImageToDataUrl(img);
            imgPart['detail'] = 'auto';
            parts.push(imgPart);
          }
          const userItem: Record<string, Object> = {};
          userItem['role'] = 'user';
          userItem['content'] = parts;
          input.push(userItem);
        }
      }
    }

    const body: Record<string, Object> = {};
    body['model'] = model;
    body['stream'] = stream;
    body['input'] = input;
    if (systemPrompt.length > 0) {
      body['instructions'] = systemPrompt;
    }
    if (profile.reasoningEffort !== AiReasoningEffort.DEFAULT) {
      const reasonObj: Record<string, Object> = {};
      reasonObj['effort'] = profile.reasoningEffort;
      body['reasoning'] = reasonObj;
    }
    if (toolsJson !== null && toolsJson.length > 0) {
      const flatTools: Array<Record<string, Object>> = [];
      for (let i: number = 0; i < toolsJson.length; i++) {
        const entry: Record<string, Object> = toolsJson[i];
        const fn: Record<string, Object> = JsonFieldReader.obj(entry, 'function') ?? entry;
        const name: string = JsonFieldReader.str(fn, 'name').trim();
        if (name.length === 0) {
          continue;
        }
        const flat: Record<string, Object> = {};
        flat['type'] = 'function';
        flat['name'] = name;
        flat['description'] = JsonFieldReader.str(fn, 'description');
        const emptyParams: Record<string, Object> = {};
        flat['parameters'] = JsonFieldReader.obj(fn, 'parameters') ?? emptyParams;
        flatTools.push(flat);
      }
      if (flatTools.length > 0) {
        body['tools'] = flatTools;
        body['tool_choice'] = 'auto';
      }
    }
    return body;
  }

  private static buildAnthropicMessagesPayload(
    profile: AiAgentProfile,
    model: string,
    systemPrompt: string,
    turns: Array<TurnPayload>,
    toolsJson: Array<Record<string, Object>> | null,
    stream: boolean,
    disableToolCalls: boolean = false
  ): Record<string, Object> {
    const body: Record<string, Object> = {};
    body['model'] = model;
    body['stream'] = stream;
    if (systemPrompt.length > 0) {
      body['system'] = systemPrompt;
    }

    let canEnableThinking: boolean = profile.reasoningEffort !== AiReasoningEffort.DEFAULT;
    if (canEnableThinking) {
      for (let i: number = 0; i < turns.length; i++) {
        const turn: TurnPayload = turns[i];
        const tCalls: Array<StreamToolCall> = turn.toolCalls ?? [];
        if (turn.role === TurnRole.ASSISTANT && tCalls.length > 0) {
          const blocks: Array<ThinkingBlockPayload> = turn.thinkingBlocks ?? [];
          let hasSigned: boolean = false;
          for (let b: number = 0; b < blocks.length; b++) {
            if (AiStreamingTransport.isValidSignedAnthropicBlock(blocks[b])) {
              hasSigned = true;
              break;
            }
          }
          if (!hasSigned) {
            canEnableThinking = false;
            break;
          }
        }
      }
    }

    if (canEnableThinking) {
      let budget: number = 4096;
      let maxTokens: number = 12288;
      if (profile.reasoningEffort === AiReasoningEffort.LOW) {
        budget = 2048;
        maxTokens = 8192;
      } else if (profile.reasoningEffort === AiReasoningEffort.MEDIUM) {
        budget = 4096;
        maxTokens = 12288;
      } else if (profile.reasoningEffort === AiReasoningEffort.HIGH) {
        budget = 8192;
        maxTokens = 16384;
      } else if (profile.reasoningEffort === AiReasoningEffort.XHIGH) {
        budget = 16384;
        maxTokens = 24576;
      }
      const thinkObj: Record<string, Object> = {};
      thinkObj['type'] = 'enabled';
      thinkObj['budget_tokens'] = budget;
      body['thinking'] = thinkObj;
      body['max_tokens'] = maxTokens;
    } else {
      body['max_tokens'] = AiStreamingTransport.isLegacyClaude3ModelId(model) ? 4096 : 8192;
      body['temperature'] = AiStreamingTransport.clampNumber(profile.temperature, 0.0, 1.0);
    }

    const messages: Array<Record<string, Object>> = [];
    const appendRoleBlocks = (role: string, blocks: Array<Record<string, Object>>): void => {
      if (blocks.length === 0) {
        return;
      }
      if (messages.length > 0) {
        const last: Record<string, Object> = messages[messages.length - 1];
        if (JsonFieldReader.str(last, 'role') === role) {
          const existing: Array<Object> = JsonFieldReader.arr(last, 'content');
          for (let i: number = 0; i < blocks.length; i++) {
            existing.push(blocks[i]);
          }
          return;
        }
      }
      const entry: Record<string, Object> = {};
      entry['role'] = role;
      entry['content'] = blocks;
      messages.push(entry);
    };

    for (let i: number = 0; i < turns.length; i++) {
      const turn: TurnPayload = turns[i];
      if (turn.role === TurnRole.TOOL) {
        const callId: string = (turn.toolCallId ?? '').trim();
        if (callId.length === 0) {
          continue;
        }
        const blk: Record<string, Object> = {};
        blk['type'] = 'tool_result';
        blk['tool_use_id'] = callId;
        blk['content'] = turn.content;
        appendRoleBlocks('user', [blk]);
      } else if (turn.role === TurnRole.ASSISTANT) {
        const blocks: Array<Record<string, Object>> = [];
        const tBlocks: Array<ThinkingBlockPayload> = turn.thinkingBlocks ?? [];
        for (let b: number = 0; b < tBlocks.length; b++) {
          const tb: ThinkingBlockPayload = tBlocks[b];
          if (!AiStreamingTransport.isValidSignedAnthropicBlock(tb)) {
            continue;
          }
          if (tb.type === 'redacted_thinking') {
            const redBlk: Record<string, Object> = {};
            redBlk['type'] = 'redacted_thinking';
            redBlk['data'] = tb.thinking;
            blocks.push(redBlk);
          } else {
            const thBlk: Record<string, Object> = {};
            thBlk['type'] = 'thinking';
            thBlk['thinking'] = tb.thinking;
            thBlk['signature'] = tb.signature ?? '';
            blocks.push(thBlk);
          }
        }
        if (turn.content.trim().length > 0) {
          const txtBlk: Record<string, Object> = {};
          txtBlk['type'] = 'text';
          txtBlk['text'] = turn.content;
          blocks.push(txtBlk);
        }
        const tCalls: Array<StreamToolCall> = turn.toolCalls ?? [];
        for (let t: number = 0; t < tCalls.length; t++) {
          const tc: StreamToolCall = tCalls[t];
          if (tc.id.trim().length === 0 || tc.name.trim().length === 0) {
            continue;
          }
          const rawArgs: string = tc.argumentsJson.trim().length > 0 ? tc.argumentsJson : '{}';
          const inputObj: Record<string, Object> = JsonFieldReader.parseRecord(rawArgs) ?? {};
          const tuBlk: Record<string, Object> = {};
          tuBlk['type'] = 'tool_use';
          tuBlk['id'] = tc.id;
          tuBlk['name'] = tc.name;
          tuBlk['input'] = inputObj;
          blocks.push(tuBlk);
        }
        appendRoleBlocks('assistant', blocks);
      } else if (turn.role === TurnRole.USER) {
        const blocks: Array<Record<string, Object>> = [];
        if (turn.content.trim().length > 0) {
          const txtBlk: Record<string, Object> = {};
          txtBlk['type'] = 'text';
          txtBlk['text'] = turn.content;
          blocks.push(txtBlk);
        }
        const validImages: Array<CopilotImageAttachment> = AiStreamingTransport.filterValidImages(turn.images);
        for (let imgIdx: number = 0; imgIdx < validImages.length; imgIdx++) {
          const img: CopilotImageAttachment = validImages[imgIdx];
          const sourceObj: Record<string, Object> = {};
          sourceObj['type'] = 'base64';
          sourceObj['media_type'] = img.mimeType;
          sourceObj['data'] = img.base64Data;
          const imgBlk: Record<string, Object> = {};
          imgBlk['type'] = 'image';
          imgBlk['source'] = sourceObj;
          blocks.push(imgBlk);
        }
        appendRoleBlocks('user', blocks);
      }
    }

    while (messages.length > 0 && JsonFieldReader.str(messages[0], 'role') !== 'user') {
      messages.shift();
    }
    body['messages'] = messages;

    if (toolsJson !== null && toolsJson.length > 0) {
      const anthropicTools: Array<Record<string, Object>> = [];
      for (let i: number = 0; i < toolsJson.length; i++) {
        const entry: Record<string, Object> = toolsJson[i];
        const fn: Record<string, Object> = JsonFieldReader.obj(entry, 'function') ?? entry;
        const name: string = JsonFieldReader.str(fn, 'name').trim();
        if (name.length === 0) {
          continue;
        }
        let schema: Record<string, Object> | null = JsonFieldReader.obj(fn, 'parameters');
        if (schema === null) {
          schema = {};
          schema['type'] = 'object';
          const emptyProps: Record<string, Object> = {};
          schema['properties'] = emptyProps;
        }
        const toolObj: Record<string, Object> = {};
        toolObj['name'] = name;
        toolObj['description'] = JsonFieldReader.str(fn, 'description');
        toolObj['input_schema'] = schema;
        anthropicTools.push(toolObj);
      }
      if (anthropicTools.length > 0) {
        body['tools'] = anthropicTools;
        const tcChoice: Record<string, Object> = {};
        tcChoice['type'] = disableToolCalls ? 'none' : 'auto';
        body['tool_choice'] = tcChoice;
      }
    }

    return body;
  }

  private static buildGeminiPayload(
    profile: AiAgentProfile,
    model: string,
    systemPrompt: string,
    turns: Array<TurnPayload>,
    toolsJson: Array<Record<string, Object>> | null
  ): Record<string, Object> {
    const body: Record<string, Object> = {};
    if (systemPrompt.length > 0) {
      const textPart: Record<string, Object> = {};
      textPart['text'] = systemPrompt;
      const sysInst: Record<string, Object> = {};
      sysInst['parts'] = [textPart];
      body['systemInstruction'] = sysInst;
    }

    const slash: number = model.lastIndexOf('/');
    const normModel: string = (slash >= 0 && slash + 1 < model.length ? model.substring(slash + 1) : model).toLowerCase();
    const isGemini4: boolean = normModel.startsWith('gemini-4');
    const genConfig: Record<string, Object> = {};
    if (!isGemini4) {
      genConfig['temperature'] = AiStreamingTransport.clampNumber(profile.temperature, 0.0, 2.0);
    }
    if (profile.reasoningEffort !== AiReasoningEffort.DEFAULT) {
      const useLevel: boolean = normModel.startsWith('gemini-3') || isGemini4;
      const thinkingCfg: Record<string, Object> = {};
      thinkingCfg['includeThoughts'] = true;
      if (useLevel) {
        let level: string = 'MEDIUM';
        if (profile.reasoningEffort === AiReasoningEffort.LOW) {
          level = 'LOW';
        } else if (profile.reasoningEffort === AiReasoningEffort.MEDIUM) {
          level = 'MEDIUM';
        } else if (profile.reasoningEffort === AiReasoningEffort.HIGH) {
          level = 'HIGH';
        } else if (profile.reasoningEffort === AiReasoningEffort.XHIGH) {
          level = AiModelCapabilitiesResolver.isGeminiXHighThinkingModelId(normModel) ? 'XHIGH' : 'HIGH';
        }
        thinkingCfg['thinkingLevel'] = level;
      } else {
        let budget: number = 6144;
        if (profile.reasoningEffort === AiReasoningEffort.LOW) {
          budget = 2048;
        } else if (profile.reasoningEffort === AiReasoningEffort.MEDIUM) {
          budget = 6144;
        } else if (profile.reasoningEffort === AiReasoningEffort.HIGH) {
          budget = 16384;
        } else if (profile.reasoningEffort === AiReasoningEffort.XHIGH) {
          budget = 24576;
        }
        thinkingCfg['thinkingBudget'] = budget;
      }
      genConfig['thinkingConfig'] = thinkingCfg;
    }
    if (Object.keys(genConfig).length > 0) {
      body['generationConfig'] = genConfig;
    }

    const callById: Map<string, StreamToolCall> = new Map<string, StreamToolCall>();
    for (let i: number = 0; i < turns.length; i++) {
      const t: TurnPayload = turns[i];
      if (t.role === TurnRole.ASSISTANT) {
        const tCalls: Array<StreamToolCall> = t.toolCalls ?? [];
        for (let j: number = 0; j < tCalls.length; j++) {
          if (tCalls[j].id.trim().length > 0) {
            callById.set(tCalls[j].id, tCalls[j]);
          }
        }
      }
    }

    const contents: Array<Record<string, Object>> = [];
    const appendParts = (role: string, parts: Array<Record<string, Object>>): void => {
      if (parts.length === 0) {
        return;
      }
      if (contents.length > 0) {
        const last: Record<string, Object> = contents[contents.length - 1];
        if (JsonFieldReader.str(last, 'role') === role) {
          const existing: Array<Object> = JsonFieldReader.arr(last, 'parts');
          for (let i: number = 0; i < parts.length; i++) {
            existing.push(parts[i]);
          }
          return;
        }
      }
      const entry: Record<string, Object> = {};
      entry['role'] = role;
      entry['parts'] = parts;
      contents.push(entry);
    };

    for (let i: number = 0; i < turns.length; i++) {
      const turn: TurnPayload = turns[i];
      if (turn.role === TurnRole.TOOL) {
        const matched: StreamToolCall | undefined = turn.toolCallId !== undefined
          ? callById.get(turn.toolCallId)
          : undefined;
        const fnName: string = (turn.toolName ?? '').trim().length > 0
          ? (turn.toolName ?? '').trim()
          : (matched !== undefined ? matched.name : '');
        if (fnName.length === 0) {
          continue;
        }
        let respObj: Record<string, Object> | null = JsonFieldReader.parseRecord(turn.content);
        if (respObj === null) {
          respObj = {};
          try {
            const parsedAny: Object | null = JSON.parse(turn.content);
            if (Array.isArray(parsedAny)) {
              respObj['result'] = parsedAny as Array<Object>;
            } else {
              respObj['result'] = turn.content;
            }
          } catch (err) {
            CohavoraLogger.debug(TRANSPORT_LOG_TAG, 'buildGeminiBody.parseResultJson', CohavoraLogger.formatSafeError(err as Object));
            respObj['result'] = turn.content;
          }
        }
        const frObj: Record<string, Object> = {};
        frObj['name'] = fnName;
        frObj['response'] = respObj;
        const partObj: Record<string, Object> = {};
        partObj['functionResponse'] = frObj;
        appendParts('user', [partObj]);
      } else if (turn.role === TurnRole.ASSISTANT) {
        const parts: Array<Record<string, Object>> = [];
        const tBlocks: Array<ThinkingBlockPayload> = turn.thinkingBlocks ?? [];
        let geminiSig: string = '';
        for (let b: number = tBlocks.length - 1; b >= 0; b--) {
          if (tBlocks[b].type === 'gemini_thought' && (tBlocks[b].signature ?? '').trim().length > 0) {
            geminiSig = (tBlocks[b].signature ?? '').trim();
            break;
          }
        }
        const tCalls: Array<StreamToolCall> = turn.toolCalls ?? [];
        if (turn.content.trim().length > 0) {
          const textPart: Record<string, Object> = {};
          textPart['text'] = turn.content;
          if (tCalls.length === 0 && geminiSig.length > 0) {
            textPart['thoughtSignature'] = geminiSig;
          }
          parts.push(textPart);
        } else if (tCalls.length === 0 && geminiSig.length > 0) {
          const sigPart: Record<string, Object> = {};
          sigPart['thoughtSignature'] = geminiSig;
          parts.push(sigPart);
        }

        let anyToolHasSig: boolean = false;
        for (let t: number = 0; t < tCalls.length; t++) {
          if (tCalls[t].name.trim().length > 0 && (tCalls[t].thoughtSignature ?? '').trim().length > 0) {
            anyToolHasSig = true;
            break;
          }
        }
        let attachedFallback: boolean = false;
        for (let t: number = 0; t < tCalls.length; t++) {
          const tc: StreamToolCall = tCalls[t];
          if (tc.name.trim().length === 0) {
            continue;
          }
          const rawArgs: string = tc.argumentsJson.trim().length > 0 ? tc.argumentsJson : '{}';
          const argsObj: Record<string, Object> = JsonFieldReader.parseRecord(rawArgs) ?? {};
          const fcObj: Record<string, Object> = {};
          fcObj['name'] = tc.name;
          fcObj['args'] = argsObj;
          const partObj: Record<string, Object> = {};
          partObj['functionCall'] = fcObj;
          const tcSig: string = (tc.thoughtSignature ?? '').trim();
          if (tcSig.length > 0) {
            partObj['thoughtSignature'] = tcSig;
          } else if (!anyToolHasSig && !attachedFallback && geminiSig.length > 0) {
            partObj['thoughtSignature'] = geminiSig;
            attachedFallback = true;
          }
          parts.push(partObj);
        }
        appendParts('model', parts);
      } else if (turn.role === TurnRole.USER) {
        const parts: Array<Record<string, Object>> = [];
        if (turn.content.trim().length > 0) {
          const txtPart: Record<string, Object> = {};
          txtPart['text'] = turn.content;
          parts.push(txtPart);
        }
        const validImages: Array<CopilotImageAttachment> = AiStreamingTransport.filterValidImages(turn.images);
        for (let imgIdx: number = 0; imgIdx < validImages.length; imgIdx++) {
          const img: CopilotImageAttachment = validImages[imgIdx];
          const inlineObj: Record<string, Object> = {};
          inlineObj['mimeType'] = img.mimeType;
          inlineObj['data'] = img.base64Data;
          const imgPart: Record<string, Object> = {};
          imgPart['inlineData'] = inlineObj;
          parts.push(imgPart);
        }
        appendParts('user', parts);
      }
    }

    while (contents.length > 0 && JsonFieldReader.str(contents[0], 'role') !== 'user') {
      contents.shift();
    }
    body['contents'] = contents;

    if (toolsJson !== null && toolsJson.length > 0) {
      const decls: Array<Record<string, Object>> = [];
      for (let i: number = 0; i < toolsJson.length; i++) {
        const entry: Record<string, Object> = toolsJson[i];
        const fn: Record<string, Object> = JsonFieldReader.obj(entry, 'function') ?? entry;
        const name: string = JsonFieldReader.str(fn, 'name').trim();
        if (name.length === 0) {
          continue;
        }
        const decl: Record<string, Object> = {};
        decl['name'] = name;
        decl['description'] = JsonFieldReader.str(fn, 'description');
        const rawSchema: Record<string, Object> | null = JsonFieldReader.obj(fn, 'parameters');
        if (rawSchema !== null) {
          const cleaned: Record<string, Object> = AiStreamingTransport.sanitizeGeminiSchema(rawSchema, true);
          if (Object.keys(cleaned).length > 0) {
            decl['parameters'] = cleaned;
          }
        }
        decls.push(decl);
      }
      if (decls.length > 0) {
        const declWrapper: Record<string, Object> = {};
        declWrapper['functionDeclarations'] = decls;
        body['tools'] = [declWrapper];
        const fcCfg: Record<string, Object> = {};
        fcCfg['mode'] = 'AUTO';
        const toolCfg: Record<string, Object> = {};
        toolCfg['functionCallingConfig'] = fcCfg;
        body['toolConfig'] = toolCfg;
      }
    }
    return body;
  }

  private static filterValidImages(images?: Array<CopilotImageAttachment>): Array<CopilotImageAttachment> {
    if (images === undefined || images.length === 0) {
      return [];
    }
    const out: Array<CopilotImageAttachment> = [];
    for (let i: number = 0; i < images.length; i++) {
      if (isValidCopilotImageAttachment(images[i])) {
        out.push(images[i]);
      }
    }
    return out;
  }

  public static sanitizeGeminiSchema(
    schema: Record<string, Object>,
    isRoot: boolean
  ): Record<string, Object> {
    const keys: Array<string> = Object.keys(schema);
    if (keys.length === 0) {
      return {};
    }
    const out: Record<string, Object> = {};
    let upperType: string = '';

    for (let i: number = 0; i < keys.length; i++) {
      const k: string = keys[i];
      if (k === 'additionalProperties' || k === '$schema' || k === '$id' || k === 'default') {
        continue;
      }
      const v: Object | undefined = schema[k];
      if (v === undefined || v === null) {
        continue;
      }
      if (k === 'type' && typeof v === 'string') {
        upperType = v.trim().toUpperCase();
        out[k] = upperType;
      } else if (k === 'properties') {
        const propsObj: Record<string, Object> | null = JsonFieldReader.asRecord(v);
        if (propsObj !== null) {
          const cleanProps: Record<string, Object> = {};
          const propKeys: Array<string> = Object.keys(propsObj);
          for (let j: number = 0; j < propKeys.length; j++) {
            const pk: string = propKeys[j];
            const pv: Object | undefined = propsObj[pk];
            const pvRec: Record<string, Object> | null = JsonFieldReader.asRecord(pv);
            if (pvRec !== null) {
              cleanProps[pk] = AiStreamingTransport.sanitizeGeminiSchema(pvRec, false);
            } else if (pv !== undefined && pv !== null) {
              cleanProps[pk] = pv;
            }
          }
          out[k] = cleanProps;
        }
      } else if (k === 'items') {
        const itemsObj: Record<string, Object> | null = JsonFieldReader.asRecord(v);
        if (itemsObj !== null) {
          out[k] = AiStreamingTransport.sanitizeGeminiSchema(itemsObj, false);
        } else {
          out[k] = v;
        }
      } else {
        out[k] = v;
      }
    }

    if (isRoot && upperType === 'OBJECT') {
      const cleanProps: Record<string, Object> | null = JsonFieldReader.obj(out, 'properties');
      if (cleanProps === null || Object.keys(cleanProps).length === 0) {
        return {};
      }
    }
    return out;
  }

  private static parseNonStreamingJsonSync(payload: string, cleanKey: string): StreamCompletedMessage {
    const root: Record<string, Object> | null = JsonFieldReader.parseRecord(payload);
    if (root === null) {
      throw new Error('Invalid JSON response from agent endpoint.');
    }
    const errVal: Object | undefined = root['error'];
    if (errVal !== undefined && errVal !== null && errVal !== false) {
      throw new Error(
        AiEndpointResolver.sanitizeErrorMessage(AiEndpointResolver.extractErrorText(root), 0, cleanKey)
      );
    }

    let rawText: string = '';
    let rawThinking: string = '';
    const toolCalls: Array<StreamToolCall> = [];
    const thinkingBlocks: Array<ThinkingBlockPayload> = [];
    let finishReason: string = '';

    const choices: Array<Object> = JsonFieldReader.arr(root, 'choices');
    if (choices.length > 0) {
      const first: Record<string, Object> = JsonFieldReader.asRecord(choices[0]) ?? {};
      finishReason = JsonFieldReader.str(first, 'finish_reason');
      const msgObj: Record<string, Object> | null = JsonFieldReader.obj(first, 'message');
      if (msgObj !== null) {
        const rContent: Object | undefined = msgObj['reasoning_content'];
        const rPlain: Object | undefined = msgObj['reasoning'];
        if (typeof rContent === 'string') {
          rawThinking = rContent;
        } else if (typeof rPlain === 'string') {
          rawThinking = rPlain;
        }
        rawText = AiStreamingTransport.extractTextFromContentValue(msgObj['content']);
        const tcArr: Array<Object> = JsonFieldReader.arr(msgObj, 'tool_calls');
        if (tcArr.length > 0) {
          const tcState: SseParseState = new SseParseState();
          AiStreamingTransport.accumulateOpenAiChatToolCalls(tcArr, tcState);
          const fin: Array<StreamToolCall> = tcState.finalizeToolCalls();
          for (let i: number = 0; i < fin.length; i++) {
            toolCalls.push(fin[i]);
          }
        }
      }
      if (rawText.length === 0) {
        const txt: Object | undefined = first['text'];
        if (typeof txt === 'string') {
          rawText = txt;
        }
      }
    } else if (typeof root['output_text'] === 'string') {
      rawText = root['output_text'] as string;
    } else if (Array.isArray(root['output'])) {
      const outArr: Array<Object> = root['output'] as Array<Object>;
      let textOut: string = '';
      let reasonOut: string = '';
      for (let i: number = 0; i < outArr.length; i++) {
        const outObj: Record<string, Object> | null = JsonFieldReader.asRecord(outArr[i]);
        if (outObj === null) {
          continue;
        }
        const typeStr: string = JsonFieldReader.str(outObj, 'type');
        if (typeStr === 'function_call') {
          const name: string = JsonFieldReader.str(outObj, 'name');
          if (name.length > 0) {
            const callId: string = JsonFieldReader.str(outObj, 'call_id').trim();
            const itemId: string = JsonFieldReader.str(outObj, 'id').trim();
            const argsRaw: string = JsonFieldReader.str(outObj, 'arguments').trim();
            toolCalls.push({
              id: callId.length > 0 ? callId : (itemId.length > 0 ? itemId : nextFallbackCallId(toolCalls.length)),
              name: name,
              argumentsJson: argsRaw.length > 0 ? argsRaw : '{}'
            });
          }
          continue;
        }
        if (typeStr === 'reasoning') {
          const summaryArr: Array<Object> = JsonFieldReader.arr(outObj, 'summary');
          for (let sIdx: number = 0; sIdx < summaryArr.length; sIdx++) {
            const sRec: Record<string, Object> | null = JsonFieldReader.asRecord(summaryArr[sIdx]);
            if (sRec !== null) {
              const t: string = JsonFieldReader.str(sRec, 'text');
              if (t.length > 0) {
                reasonOut += t;
              }
            }
          }
        }
        const contentArr: Array<Object> = JsonFieldReader.arr(outObj, 'content');
        for (let j: number = 0; j < contentArr.length; j++) {
          const cRec: Record<string, Object> | null = JsonFieldReader.asRecord(contentArr[j]);
          if (cRec !== null) {
            const t: string = JsonFieldReader.str(cRec, 'text');
            if (t.length > 0) {
              textOut += t;
            }
          }
        }
      }
      rawText = textOut;
      rawThinking = reasonOut;
    } else if (
      Array.isArray(root['content']) &&
      (JsonFieldReader.str(root, 'type') === 'message' || JsonFieldReader.str(root, 'role') === 'assistant')
    ) {
      const contentArr: Array<Object> = root['content'] as Array<Object>;
      finishReason = JsonFieldReader.str(root, 'stop_reason');
      let textOut: string = '';
      let reasonOut: string = '';
      for (let i: number = 0; i < contentArr.length; i++) {
        const block: Record<string, Object> | null = JsonFieldReader.asRecord(contentArr[i]);
        if (block === null) {
          continue;
        }
        const bType: string = JsonFieldReader.str(block, 'type');
        if (bType === 'text') {
          textOut += JsonFieldReader.str(block, 'text');
        } else if (bType === 'thinking') {
          const t: string = JsonFieldReader.str(block, 'thinking');
          const sig: string = JsonFieldReader.str(block, 'signature');
          if (t.length > 0) {
            if (reasonOut.length > 0) {
              reasonOut += '\n';
            }
            reasonOut += t;
          }
          if (t.length > 0 && sig.length > 0) {
            thinkingBlocks.push({ type: 'thinking', thinking: t, signature: sig });
          }
        } else if (bType === 'redacted_thinking') {
          const data: string = JsonFieldReader.str(block, 'data');
          if (data.length > 0) {
            thinkingBlocks.push({ type: 'redacted_thinking', thinking: data, signature: '' });
          }
        } else if (bType === 'tool_use') {
          const name: string = JsonFieldReader.str(block, 'name');
          if (name.length > 0) {
            const id: string = JsonFieldReader.str(block, 'id').trim();
            const inputObj: Record<string, Object> | null = JsonFieldReader.obj(block, 'input');
            toolCalls.push({
              id: id.length > 0 ? id : nextFallbackCallId(toolCalls.length),
              name: name,
              argumentsJson: inputObj !== null ? JSON.stringify(inputObj) : '{}'
            });
          }
        }
      }
      rawText = textOut;
      rawThinking = reasonOut;
    } else if (root['candidates'] !== undefined || root['promptFeedback'] !== undefined) {
      const gState: SseParseState = new SseParseState();
      const gem: ParsedSseDelta = AiStreamingTransport.parseGeminiDelta(root, gState, cleanKey);
      if (gem.error.length > 0) {
        throw new Error(gem.error);
      }
      rawText = gem.contentDelta;
      rawThinking = gem.thinkingDelta;
      finishReason = gem.finishReason;
      for (let i: number = 0; i < gem.thinkingBlocks.length; i++) {
        thinkingBlocks.push(gem.thinkingBlocks[i]);
      }
      const fin: Array<StreamToolCall> = gState.finalizeToolCalls();
      for (let i: number = 0; i < fin.length; i++) {
        toolCalls.push(fin[i]);
      }
    } else {
      const msgRec: Record<string, Object> | null = JsonFieldReader.obj(root, 'message');
      if (msgRec !== null) {
        rawText = AiStreamingTransport.extractTextFromContentValue(msgRec['content']);
      } else {
        const fallbackKeys: Array<string> = ['reply', 'response', 'content', 'text'];
        for (let i: number = 0; i < fallbackKeys.length; i++) {
          const val: Object | undefined = root[fallbackKeys[i]];
          if (typeof val === 'string' && val.length > 0) {
            rawText = val;
            break;
          }
        }
      }
    }

    let finalContent: string = rawText;
    let finalThinking: string = rawThinking;
    if (rawThinking.length === 0 && rawText.length > 0) {
      const filter: ThinkTagStreamFilter = new ThinkTagStreamFilter();
      const f1: ThinkFilterOutput = filter.feed(rawText);
      const f2: ThinkFilterOutput = filter.flush();
      finalContent = f1.content + f2.content;
      finalThinking = f1.thinking + f2.thinking;
    }

    return {
      content: finalContent,
      thinking: finalThinking,
      toolCalls: toolCalls,
      thinkingBlocks: thinkingBlocks,
      finishReason: finishReason
    };
  }

  private static accumulateOpenAiChatToolCalls(arr: Array<Object>, state: SseParseState): boolean {
    let updated: boolean = false;
    for (let i: number = 0; i < arr.length; i++) {
      const tcObj: Record<string, Object> | null = JsonFieldReader.asRecord(arr[i]);
      if (tcObj === null) {
        continue;
      }
      const index: number = tcObj['index'] !== undefined && tcObj['index'] !== null
        ? JsonFieldReader.num(tcObj, 'index', i)
        : i;
      const entry: MutableToolCall = state.entry(index);
      const idVal: Object | undefined = tcObj['id'];
      if (typeof idVal === 'string' && idVal.length > 0) {
        entry.id = idVal;
        updated = true;
      }
      const fn: Record<string, Object> | null = JsonFieldReader.obj(tcObj, 'function');
      if (fn !== null) {
        const nameVal: Object | undefined = fn['name'];
        if (typeof nameVal === 'string' && nameVal.length > 0) {
          entry.name = nameVal;
          updated = true;
        }
        const argsVal: Object | undefined = fn['arguments'];
        if (typeof argsVal === 'string' && argsVal.length > 0) {
          entry.arguments += argsVal;
          updated = true;
        }
      }
    }
    return updated;
  }

  private static parseOpenAiChatDelta(obj: Record<string, Object>, state: SseParseState): ParsedSseDelta {
    const choices: Array<Object> = JsonFieldReader.arr(obj, 'choices');
    if (choices.length > 0) {
      const first: Record<string, Object> | null = JsonFieldReader.asRecord(choices[0]);
      if (first === null) {
        return emptyParsedDelta();
      }
      const deltaObj: Record<string, Object> | null = JsonFieldReader.obj(first, 'delta');
      let reasoning: string = '';
      if (deltaObj !== null) {
        if (typeof deltaObj['reasoning_content'] === 'string') {
          reasoning = deltaObj['reasoning_content'] as string;
        } else if (typeof deltaObj['reasoning'] === 'string') {
          reasoning = deltaObj['reasoning'] as string;
        }
      }
      let text: string = deltaObj !== null
        ? AiStreamingTransport.extractTextFromContentValue(deltaObj['content'])
        : '';
      if (text.length === 0 && deltaObj !== null && typeof deltaObj['text'] === 'string') {
        text = deltaObj['text'] as string;
      }
      if (text.length === 0 && typeof first['text'] === 'string') {
        text = first['text'] as string;
      }

      let tcUpdated: boolean = false;
      if (deltaObj !== null) {
        const deltaTools: Array<Object> = JsonFieldReader.arr(deltaObj, 'tool_calls');
        if (deltaTools.length > 0) {
          tcUpdated = AiStreamingTransport.accumulateOpenAiChatToolCalls(deltaTools, state);
        }
      }

      const msgObj: Record<string, Object> | null = JsonFieldReader.obj(first, 'message');
      if (msgObj !== null) {
        if (reasoning.length === 0) {
          if (typeof msgObj['reasoning_content'] === 'string') {
            reasoning = msgObj['reasoning_content'] as string;
          } else if (typeof msgObj['reasoning'] === 'string') {
            reasoning = msgObj['reasoning'] as string;
          }
        }
        if (text.length === 0) {
          text = AiStreamingTransport.extractTextFromContentValue(msgObj['content']);
        }
        const msgTools: Array<Object> = JsonFieldReader.arr(msgObj, 'tool_calls');
        if (msgTools.length > 0) {
          tcUpdated = AiStreamingTransport.accumulateOpenAiChatToolCalls(msgTools, state) || tcUpdated;
        }
      }

      const finishReason: string = typeof first['finish_reason'] === 'string'
        ? (first['finish_reason'] as string)
        : '';
      return {
        contentDelta: text,
        thinkingDelta: reasoning,
        toolCallsUpdated: tcUpdated,
        thinkingBlocks: [],
        finishReason: finishReason,
        isDone: false,
        error: ''
      };
    }

    const directKeys: Array<string> = ['delta', 'content', 'text', 'reply'];
    for (let i: number = 0; i < directKeys.length; i++) {
      const val: Object | undefined = obj[directKeys[i]];
      if (typeof val === 'string' && val.length > 0) {
        const out: ParsedSseDelta = emptyParsedDelta();
        out.contentDelta = val;
        return out;
      }
    }
    if (JsonFieldReader.bool(obj, 'done', false)) {
      const out: ParsedSseDelta = emptyParsedDelta();
      out.isDone = true;
      return out;
    }
    return emptyParsedDelta();
  }

  private static parseOpenAiResponsesDelta(
    eventName: string,
    obj: Record<string, Object>,
    state: SseParseState,
    cleanKey: string
  ): ParsedSseDelta {
    const eventType: string = eventName.length > 0 ? eventName : JsonFieldReader.str(obj, 'type');

    const resolveOutputIndex = (): number => {
      if (obj['output_index'] !== undefined && obj['output_index'] !== null) {
        return JsonFieldReader.num(obj, 'output_index', 0);
      }
      return state.getLastToolIndex();
    };

    const applyFunctionCallItem = (
      index: number,
      item: Record<string, Object> | null,
      overwriteArgs: boolean
    ): boolean => {
      if (item === null || JsonFieldReader.str(item, 'type') !== 'function_call') {
        return false;
      }
      const entry: MutableToolCall = state.entry(index);
      const callId: string = JsonFieldReader.str(item, 'call_id');
      const itemId: string = JsonFieldReader.str(item, 'id');
      if (callId.length > 0) {
        entry.id = callId;
      } else if (entry.id.length === 0 && itemId.length > 0) {
        entry.id = itemId;
      }
      const name: string = JsonFieldReader.str(item, 'name');
      if (name.length > 0) {
        entry.name = name;
      }
      const args: string = JsonFieldReader.str(item, 'arguments');
      if (args.length > 0 && (overwriteArgs || entry.arguments.length === 0)) {
        entry.arguments = args;
      }
      return true;
    };

    const out: ParsedSseDelta = emptyParsedDelta();
    if (eventType === 'response.output_text.delta') {
      out.contentDelta = typeof obj['delta'] === 'string' ? (obj['delta'] as string) : '';
      return out;
    }
    if (
      eventType === 'response.reasoning_summary_text.delta' ||
      eventType === 'response.reasoning_text.delta' ||
      eventType === 'response.reasoning.delta'
    ) {
      out.thinkingDelta = typeof obj['delta'] === 'string' ? (obj['delta'] as string) : '';
      return out;
    }
    if (eventType === 'response.output_item.added') {
      const idx: number = obj['output_index'] !== undefined && obj['output_index'] !== null
        ? JsonFieldReader.num(obj, 'output_index', state.toolCalls.size)
        : state.toolCalls.size;
      out.toolCallsUpdated = applyFunctionCallItem(idx, JsonFieldReader.obj(obj, 'item'), false);
      return out;
    }
    if (eventType === 'response.function_call_arguments.delta') {
      const entry: MutableToolCall = state.entry(resolveOutputIndex());
      const delta: string = typeof obj['delta'] === 'string' ? (obj['delta'] as string) : '';
      if (delta.length > 0) {
        entry.arguments += delta;
        out.toolCallsUpdated = true;
      }
      return out;
    }
    if (eventType === 'response.function_call_arguments.done') {
      const entry: MutableToolCall = state.entry(resolveOutputIndex());
      const fullArgs: string = JsonFieldReader.str(obj, 'arguments');
      if (fullArgs.length > 0) {
        entry.arguments = fullArgs;
      }
      const name: string = JsonFieldReader.str(obj, 'name');
      if (name.length > 0) {
        entry.name = name;
      }
      const callId: string = JsonFieldReader.str(obj, 'call_id');
      if (callId.length > 0) {
        entry.id = callId;
      }
      out.toolCallsUpdated = true;
      return out;
    }
    if (eventType === 'response.output_item.done') {
      out.toolCallsUpdated = applyFunctionCallItem(
        resolveOutputIndex(),
        JsonFieldReader.obj(obj, 'item'),
        true
      );
      return out;
    }
    if (eventType === 'response.completed' || eventType === 'response.done') {
      if (state.toolCalls.size === 0) {
        const respObj: Record<string, Object> | null = JsonFieldReader.obj(obj, 'response');
        const outArr: Array<Object> = respObj !== null
          ? JsonFieldReader.arr(respObj, 'output')
          : JsonFieldReader.arr(obj, 'output');
        for (let i: number = 0; i < outArr.length; i++) {
          applyFunctionCallItem(i, JsonFieldReader.asRecord(outArr[i]), true);
        }
      }
      out.toolCallsUpdated = state.toolCalls.size > 0;
      out.isDone = true;
      return out;
    }
    if (eventType === 'response.failed' || eventType === 'error') {
      let rawErr: string = JsonFieldReader.str(obj, 'message').trim();
      if (rawErr.length === 0) {
        const respObj: Record<string, Object> | null = JsonFieldReader.obj(obj, 'response');
        const errObj: Record<string, Object> | null = respObj !== null
          ? JsonFieldReader.obj(respObj, 'error')
          : null;
        if (errObj !== null) {
          rawErr = JsonFieldReader.str(errObj, 'message').trim();
        }
      }
      if (rawErr.length === 0) {
        rawErr = AiEndpointResolver.extractErrorText(obj);
      }
      out.error = AiEndpointResolver.sanitizeErrorMessage(rawErr, 0, cleanKey);
      return out;
    }
    return out;
  }

  private static parseAnthropicDelta(
    eventName: string,
    obj: Record<string, Object>,
    state: SseParseState,
    cleanKey: string
  ): ParsedSseDelta {
    const eventType: string = eventName.length > 0 ? eventName : JsonFieldReader.str(obj, 'type');
    const out: ParsedSseDelta = emptyParsedDelta();

    if (eventType === 'ping' || eventType === 'message_start') {
      return out;
    }
    if (eventType === 'content_block_start') {
      const index: number = JsonFieldReader.num(obj, 'index', 0);
      const block: Record<string, Object> | null = JsonFieldReader.obj(obj, 'content_block');
      if (block === null) {
        return out;
      }
      const bType: string = JsonFieldReader.str(block, 'type');
      if (bType === 'text') {
        out.contentDelta = typeof block['text'] === 'string' ? (block['text'] as string) : '';
      } else if (bType === 'thinking') {
        const acc: MutableThinkingAcc = new MutableThinkingAcc('thinking');
        const initThink: string = typeof block['thinking'] === 'string' ? (block['thinking'] as string) : '';
        const initSig: string = typeof block['signature'] === 'string' ? (block['signature'] as string) : '';
        acc.thinking += initThink;
        acc.signature += initSig;
        state.thinkingAcc.set(index, acc);
        out.thinkingDelta = initThink;
      } else if (bType === 'redacted_thinking') {
        const acc: MutableThinkingAcc = new MutableThinkingAcc('redacted_thinking');
        acc.thinking += typeof block['data'] === 'string' ? (block['data'] as string) : '';
        state.thinkingAcc.set(index, acc);
      } else if (bType === 'tool_use') {
        const entry: MutableToolCall = state.entry(index);
        entry.id = JsonFieldReader.str(block, 'id');
        entry.name = JsonFieldReader.str(block, 'name');
        state.toolCallHasDelta.delete(index);
        entry.arguments = '';
        const inputObj: Record<string, Object> | null = JsonFieldReader.obj(block, 'input');
        if (inputObj !== null && Object.keys(inputObj).length > 0) {
          entry.arguments = JSON.stringify(inputObj);
        }
        out.toolCallsUpdated = true;
      }
      return out;
    }

    if (eventType === 'content_block_delta') {
      const index: number = JsonFieldReader.num(obj, 'index', 0);
      const deltaObj: Record<string, Object> | null = JsonFieldReader.obj(obj, 'delta');
      if (deltaObj === null) {
        return out;
      }
      const dType: string = JsonFieldReader.str(deltaObj, 'type');
      if (dType === 'text_delta') {
        out.contentDelta = typeof deltaObj['text'] === 'string' ? (deltaObj['text'] as string) : '';
      } else if (dType === 'thinking_delta') {
        const chunk: string = typeof deltaObj['thinking'] === 'string' ? (deltaObj['thinking'] as string) : '';
        const acc: MutableThinkingAcc = state.getOrCreateThinking(index, 'thinking');
        acc.thinking += chunk;
        out.thinkingDelta = chunk;
      } else if (dType === 'signature_delta') {
        const acc: MutableThinkingAcc = state.getOrCreateThinking(index, 'thinking');
        acc.signature += typeof deltaObj['signature'] === 'string' ? (deltaObj['signature'] as string) : '';
      } else if (dType === 'input_json_delta') {
        const partial: string = typeof deltaObj['partial_json'] === 'string' ? (deltaObj['partial_json'] as string) : '';
        const entry: MutableToolCall = state.entry(index);
        if (!state.toolCallHasDelta.has(index)) {
          state.toolCallHasDelta.add(index);
          entry.arguments = '';
        }
        entry.arguments += partial;
        out.toolCallsUpdated = partial.length > 0;
      }
      return out;
    }

    if (eventType === 'content_block_stop') {
      const index: number = JsonFieldReader.num(obj, 'index', 0);
      const tbAcc: MutableThinkingAcc | undefined = state.thinkingAcc.get(index);
      if (tbAcc !== undefined) {
        state.thinkingAcc.delete(index);
        const tb: ThinkingBlockPayload = {
          type: tbAcc.type,
          thinking: tbAcc.thinking,
          signature: tbAcc.signature
        };
        if (AiStreamingTransport.isValidSignedAnthropicBlock(tb)) {
          out.thinkingBlocks.push(tb);
        }
      }
      const entry: MutableToolCall | undefined = state.toolCalls.get(index);
      if (entry !== undefined) {
        if (entry.arguments.length === 0) {
          entry.arguments = '{}';
        }
        state.toolCallHasDelta.delete(index);
        out.toolCallsUpdated = true;
      }
      return out;
    }

    if (eventType === 'message_delta') {
      const deltaObj: Record<string, Object> | null = JsonFieldReader.obj(obj, 'delta');
      if (deltaObj !== null && typeof deltaObj['stop_reason'] === 'string') {
        out.finishReason = deltaObj['stop_reason'] as string;
      }
      return out;
    }
    if (eventType === 'message_stop') {
      out.isDone = true;
      return out;
    }
    if (eventType === 'error') {
      let rawErr: string = AiEndpointResolver.extractErrorText(obj);
      if (rawErr.length === 0) {
        rawErr = JsonFieldReader.str(obj, 'message');
      }
      out.error = AiEndpointResolver.sanitizeErrorMessage(rawErr, 0, cleanKey);
      return out;
    }
    return out;
  }

  private static parseGeminiDelta(
    obj: Record<string, Object>,
    state: SseParseState,
    cleanKey: string
  ): ParsedSseDelta {
    const out: ParsedSseDelta = emptyParsedDelta();
    const candidates: Array<Object> = JsonFieldReader.arr(obj, 'candidates');
    if (candidates.length === 0) {
      const feedback: Record<string, Object> | null = JsonFieldReader.obj(obj, 'promptFeedback');
      const blockReason: string = feedback !== null ? JsonFieldReader.str(feedback, 'blockReason').trim() : '';
      if (blockReason.length > 0) {
        out.error = AiEndpointResolver.sanitizeErrorMessage(
          `Gemini request blocked by policy: ${blockReason}`,
          0,
          cleanKey
        );
      }
      return out;
    }

    const first: Record<string, Object> | null = JsonFieldReader.asRecord(candidates[0]);
    if (first === null) {
      return out;
    }
    const finishReason: string = JsonFieldReader.str(first, 'finishReason').trim();
    const contentObj: Record<string, Object> | null = JsonFieldReader.obj(first, 'content');
    const parts: Array<Object> = contentObj !== null ? JsonFieldReader.arr(contentObj, 'parts') : [];

    let textOut: string = '';
    let reasonOut: string = '';
    let emittedTextOrTool: boolean = false;
    let addedTool: boolean = false;

    for (let i: number = 0; i < parts.length; i++) {
      const part: Record<string, Object> | null = JsonFieldReader.asRecord(parts[i]);
      if (part === null) {
        continue;
      }
      let thoughtSig: string = '';
      if (typeof part['thoughtSignature'] === 'string') {
        thoughtSig = part['thoughtSignature'] as string;
      } else if (typeof part['thought_signature'] === 'string') {
        thoughtSig = part['thought_signature'] as string;
      }

      const fc: Record<string, Object> | null = JsonFieldReader.obj(part, 'functionCall');
      if (fc !== null) {
        const name: string = JsonFieldReader.str(fc, 'name');
        if (name.length > 0) {
          const idx: number = state.toolCalls.size;
          const entry: MutableToolCall = state.entry(idx);
          const idRaw: string = JsonFieldReader.str(fc, 'id').trim();
          entry.id = idRaw.length > 0 ? idRaw : nextFallbackCallId(idx);
          entry.name = name;
          const argsObj: Record<string, Object> | null = JsonFieldReader.obj(fc, 'args');
          entry.arguments = argsObj !== null ? JSON.stringify(argsObj) : '{}';
          entry.thoughtSignature = thoughtSig;
          emittedTextOrTool = true;
          addedTool = true;
        }
        continue;
      }

      if (part['text'] !== undefined && part['text'] !== null) {
        const text: string = typeof part['text'] === 'string' ? (part['text'] as string) : '';
        const isThought: boolean = JsonFieldReader.bool(part, 'thought', false);
        if (isThought) {
          if (text.length > 0) {
            reasonOut += text;
          }
        } else if (text.length > 0) {
          emittedTextOrTool = true;
          textOut += text;
        }
        if (thoughtSig.length > 0) {
          out.thinkingBlocks.push({ type: 'gemini_thought', thinking: '', signature: thoughtSig });
        }
        continue;
      }

      if (thoughtSig.length > 0) {
        out.thinkingBlocks.push({ type: 'gemini_thought', thinking: '', signature: thoughtSig });
      }
    }

    if (!emittedTextOrTool && GEMINI_BLOCKED_FINISH_REASONS.indexOf(finishReason) >= 0) {
      out.error = AiEndpointResolver.sanitizeErrorMessage(
        `Gemini stopped generation (${finishReason}).`,
        0,
        cleanKey
      );
      return out;
    }

    out.contentDelta = textOut;
    out.thinkingDelta = reasonOut;
    out.toolCallsUpdated = addedTool;
    out.finishReason = finishReason;
    return out;
  }

  private static extractTextFromContentValue(value: Object | undefined): string {
    if (value === undefined || value === null) {
      return '';
    }
    if (typeof value === 'string') {
      return value;
    }
    if (!Array.isArray(value)) {
      return '';
    }
    const arr: Array<Object> = value as Array<Object>;
    let out: string = '';
    for (let i: number = 0; i < arr.length; i++) {
      const part: Object = arr[i];
      if (typeof part === 'string') {
        out += part;
      } else {
        const rec: Record<string, Object> | null = JsonFieldReader.asRecord(part);
        if (rec !== null) {
          if (typeof rec['text'] === 'string' && (rec['text'] as string).length > 0) {
            out += rec['text'] as string;
          } else if (typeof rec['content'] === 'string' && (rec['content'] as string).length > 0) {
            out += rec['content'] as string;
          }
        }
      }
    }
    return out;
  }

  private static findHeaderIgnoreCase(headers: Record<string, Object>, nameLower: string): string {
    const keys: Array<string> = Object.keys(headers);
    for (let i: number = 0; i < keys.length; i++) {
      if (keys[i].toLowerCase() === nameLower) {
        const v: Object | undefined = headers[keys[i]];
        return v !== undefined && v !== null ? String(v) : '';
      }
    }
    return '';
  }

  private static isLegacyClaude3ModelId(modelId: string): boolean {
    const lower: string = modelId.trim().toLowerCase();
    return (
      lower.startsWith('claude-3-') &&
      lower.indexOf('3-5') < 0 &&
      lower.indexOf('3.5') < 0 &&
      lower.indexOf('3-7') < 0 &&
      lower.indexOf('3.7') < 0
    );
  }

  private static isValidSignedAnthropicBlock(tb: ThinkingBlockPayload): boolean {
    if (tb.type === 'redacted_thinking') {
      return tb.thinking.length > 0;
    }
    if (tb.type === 'thinking') {
      return tb.thinking.length > 0 && (tb.signature ?? '').length > 0;
    }
    return false;
  }

  private static clampNumber(val: number, min: number, max: number): number {
    if (!Number.isFinite(val)) {
      return min;
    }
    if (val < min) {
      return min;
    }
    if (val > max) {
      return max;
    }
    return val;
  }

  private static clampConnectTimeout(ms: number): number {
    if (!Number.isFinite(ms) || ms <= 0) {
      return 10000;
    }
    return Math.min(Math.max(Math.round(ms), 1000), 60000);
  }

  private static clampIdleTimeout(ms: number): number {
    if (!Number.isFinite(ms) || ms <= 0) {
      return 30000;
    }
    return Math.min(Math.max(Math.round(ms), 1000), 300000);
  }
}
