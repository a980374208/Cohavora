// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { JSON } from '@kit.ArkTS';
import { CohavoraLogger } from 'core_kernel';
import {
  AiCapabilitySupport,
  AiKeyEndpointMismatch,
  AiKeyEndpointMismatchKind,
  AiKeyEndpointMismatchSeverity,
  AiModelCapabilities,
  AiProtocolDialect
} from 'core_model';
import { JsonFieldReader } from 'core_network';
import { SafeAiHttpHelper } from './SafeAiHttpHelper';

const CAP_LOG_TAG: string = 'AiModelCapabilities';

export interface AppliedCustomHeaderFlags {
  hasAuthorization: boolean;
  hasXApiKey: boolean;
  hasAnthropicVersion: boolean;
  hasXGoogApiKey: boolean;
}

const MAX_CUSTOM_HEADER_NAME_LEN: number = 128;
const MAX_CUSTOM_HEADER_VALUE_LEN: number = 4096;
const MAX_ENDPOINT_URL_LEN: number = 2048;
const BAILIAN_CODING_ENDPOINT: string = 'https://coding.dashscope.aliyuncs.com/v1';
const BAILIAN_STANDARD_ENDPOINT: string = 'https://dashscope.aliyuncs.com/compatible-mode/v1';
const GROQ_OPENAI_ENDPOINT: string = 'https://api.groq.com/openai/v1';

const FORBIDDEN_CUSTOM_HEADER_NAMES: Array<string> = [
  'host',
  'content-length',
  'transfer-encoding',
  'connection',
  'upgrade',
  'keep-alive',
  'te',
  'trailer',
  'proxy-authenticate',
  'proxy-authorization'
];

const SENSITIVE_SPEECH_QUERY_PARAMS: Array<string> = [
  'api_key',
  'apikey',
  'key',
  'token',
  'access_token',
  'auth',
  'authorization',
  'secret',
  'password',
  'sig',
  'signature',
  'x-goog-api-key',
  'x-api-key'
];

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

const TTS_TOKEN_REGEX: RegExp = /(?:^|[^a-z0-9])tts(?:$|[^a-z0-9])/;

interface ParsedEndpointUrlParts {
  scheme: string;
  origin: string;
  host: string;
  port: string;
  path: string;
  query: string;
  hasQuery: boolean;
  hasFragment: boolean;
  hasUserInfo: boolean;
}

const RFC7230_EXTRA_SYMBOLS: string = "!#$%&'*+-.^_`|~";

const REASONING_EFFORT_WORDS: Array<string> = [
  'low',
  'medium',
  'high',
  'xhigh',
  'extra',
  'max'
];

/**
 * Resolves AI model capabilities (reasoning / vision), validates & sanitizes custom HTTP headers
 * according to RFC7230 token rules, detects API-key/endpoint mismatches, and suggests ASR models.
 */
export class AiModelCapabilitiesResolver {
  public static isLoopbackHost(host: string): boolean {
    let clean: string = host.trim().toLowerCase();
    if (clean.length === 0) {
      return false;
    }
    if (clean.startsWith('[') && clean.endsWith(']') && clean.length >= 2) {
      clean = clean.substring(1, clean.length - 1).trim();
    }
    if (clean.length === 0) {
      return false;
    }
    if (clean === 'localhost' || (clean.endsWith('.localhost') && !clean.startsWith('.'))) {
      return true;
    }
    if (AiModelCapabilitiesResolver.isIpv4Loopback(clean)) {
      return true;
    }
    return AiModelCapabilitiesResolver.isIpv6Loopback(clean);
  }

  public static isAllowedAiEndpointUri(rawUrl: string): boolean {
    const parsed: ParsedEndpointUrlParts | null = AiModelCapabilitiesResolver.parseEndpointUrlParts(rawUrl);
    if (parsed === null || parsed.hasUserInfo || parsed.hasFragment || parsed.hasQuery) {
      return false;
    }
    if (parsed.scheme !== 'https' && !(parsed.scheme === 'http' && AiModelCapabilitiesResolver.isLoopbackHost(parsed.host))) {
      return false;
    }
    return SafeAiHttpHelper.hasSafePath(parsed.path);
  }

  public static toHttpEquivalentUriString(uri: string): string {
    const trimmed: string = uri.trim();
    const lower: string = trimmed.toLowerCase();
    if (lower.startsWith('wss://')) {
      return `https://${trimmed.substring(6)}`;
    }
    if (lower.startsWith('ws://')) {
      return `http://${trimmed.substring(5)}`;
    }
    return trimmed;
  }

  public static isAllowedSpeechEndpointUri(
    uri: string,
    allowCleartextHttp: boolean = false
  ): boolean {
    const parsed: ParsedEndpointUrlParts | null = AiModelCapabilitiesResolver.parseEndpointUrlParts(uri);
    if (parsed === null || parsed.hasUserInfo || parsed.hasFragment) {
      return false;
    }
    const isWs: boolean = parsed.scheme === 'wss' || parsed.scheme === 'ws';
    const isHttp: boolean = parsed.scheme === 'https' || parsed.scheme === 'http';
    if (!isWs && !isHttp) {
      return false;
    }
    const isLoopback: boolean = AiModelCapabilitiesResolver.isLoopbackHost(parsed.host);
    if (parsed.scheme === 'ws' && !isLoopback) {
      return false;
    }
    if (parsed.scheme === 'http' && !isLoopback && !allowCleartextHttp) {
      return false;
    }
    if (isHttp && parsed.hasQuery) {
      return false;
    }
    if (isWs && parsed.hasQuery && !AiModelCapabilitiesResolver.hasSafeSpeechQueryString(parsed.query)) {
      return false;
    }
    return SafeAiHttpHelper.hasSafePath(parsed.path);
  }

  public static isSameSpeechOrigin(urlA: string, urlB: string): boolean {
    if (
      !AiModelCapabilitiesResolver.isAllowedSpeechEndpointUri(urlA, false) ||
      !AiModelCapabilitiesResolver.isAllowedSpeechEndpointUri(urlB, false)
    ) {
      return false;
    }
    const a: ParsedEndpointUrlParts | null = AiModelCapabilitiesResolver.parseEndpointUrlParts(
      AiModelCapabilitiesResolver.toHttpEquivalentUriString(urlA)
    );
    const b: ParsedEndpointUrlParts | null = AiModelCapabilitiesResolver.parseEndpointUrlParts(
      AiModelCapabilitiesResolver.toHttpEquivalentUriString(urlB)
    );
    if (a === null || b === null) {
      return false;
    }
    const portA: string = a.port.length > 0 ? a.port : (a.scheme === 'https' ? '443' : '80');
    const portB: string = b.port.length > 0 ? b.port : (b.scheme === 'https' ? '443' : '80');
    return a.scheme === b.scheme && a.host === b.host && portA === portB;
  }

  public static resolveSpeechChatCompletionsUrl(endpointUrl: string): string {
    const trimmed: string = endpointUrl.trim();
    if (!AiModelCapabilitiesResolver.isAllowedSpeechEndpointUri(trimmed, false)) {
      throw new Error('HTTPS, WSS, or loopback endpoint without embedded credentials, query, or fragment is required.');
    }
    const qIdx: number = trimmed.indexOf('?');
    const withoutQuery: string = qIdx >= 0 ? trimmed.substring(0, qIdx) : trimmed;
    const httpEquiv: string = AiModelCapabilitiesResolver.toHttpEquivalentUriString(withoutQuery);
    const parts: ParsedEndpointUrlParts = AiModelCapabilitiesResolver.parseNormalizedHttpEndpoint(httpEquiv, true);
    let path: string;
    if (parts.path.toLowerCase().endsWith('/chat/completions')) {
      path = parts.path;
    } else if (parts.path === '/') {
      path = '/v1/chat/completions';
    } else {
      path = `${parts.path}/chat/completions`;
    }
    return `${parts.origin}${path}`;
  }

  public static resolveDashScopeMultimodalGenerationUrl(endpointUrl: string): string {
    const trimmed: string = endpointUrl.trim();
    if (!AiModelCapabilitiesResolver.isAllowedSpeechEndpointUri(trimmed, false)) {
      throw new Error('HTTPS, WSS, or loopback endpoint without embedded credentials or fragment is required.');
    }
    const httpEquiv: string = AiModelCapabilitiesResolver.toHttpEquivalentUriString(trimmed);
    const parsed: ParsedEndpointUrlParts | null = AiModelCapabilitiesResolver.parseEndpointUrlParts(httpEquiv);
    if (parsed === null || !SafeAiHttpHelper.hasSafePath(parsed.path)) {
      throw new Error('Invalid endpoint URL.');
    }
    return `${parsed.origin}/api/v1/services/aigc/multimodal-generation/generation`;
  }

  public static resolveModelsUrlWithProtocol(
    endpointUrl: string,
    protocol: AiProtocolDialect,
    apiKey?: string
  ): string {
    void apiKey;
    if (protocol === AiProtocolDialect.GEMINI_SSE) {
      return AiModelCapabilitiesResolver.resolveGeminiModelsUrl(endpointUrl);
    }
    const parts: ParsedEndpointUrlParts = AiModelCapabilitiesResolver.parseNormalizedHttpEndpoint(endpointUrl, false);
    if (protocol === AiProtocolDialect.ANTHROPIC_MESSAGES_SSE) {
      let path: string;
      if (parts.path.toLowerCase().endsWith('/models')) {
        path = parts.path;
      } else if (AiModelCapabilitiesResolver.endsWithVersionSegment(parts.path)) {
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

  public static isValidCustomHeaderName(name: string): boolean {
    const trimmed: string = name.trim();
    if (trimmed.length === 0 || trimmed.length > MAX_CUSTOM_HEADER_NAME_LEN) {
      return false;
    }
    for (let i: number = 0; i < trimmed.length; i++) {
      if (!AiModelCapabilitiesResolver.isRfc7230TokenChar(trimmed.charCodeAt(i))) {
        return false;
      }
    }
    const lower: string = trimmed.toLowerCase();
    if (
      FORBIDDEN_CUSTOM_HEADER_NAMES.indexOf(lower) >= 0 ||
      lower.startsWith('proxy-') ||
      lower.startsWith('sec-')
    ) {
      return false;
    }
    return true;
  }

  public static isValidCustomHeaderValue(value: string): boolean {
    if (value.length > MAX_CUSTOM_HEADER_VALUE_LEN) {
      return false;
    }
    for (let i: number = 0; i < value.length; i++) {
      const code: number = value.charCodeAt(i);
      if (code === 0x0d || code === 0x0a || code === 0x00 || (code < 0x20 && code !== 0x09) || code === 0x7f) {
        return false;
      }
    }
    return true;
  }

  public static parseCustomHeaders(
    rawOrMap: string | Record<string, string> | undefined
  ): Record<string, string> {
    if (rawOrMap === undefined) {
      return {};
    }
    if (typeof rawOrMap !== 'string') {
      return AiModelCapabilitiesResolver.validateAndSanitizeCustomHeaders(rawOrMap);
    }
    const trimmed: string = rawOrMap.trim();
    if (trimmed.length === 0) {
      return {};
    }
    const outMap: Map<string, string> = new Map<string, string>();
    const lowerToKey: Map<string, string> = new Map<string, string>();
    if (trimmed.startsWith('{')) {
      const obj: Record<string, Object> | null = JsonFieldReader.parseRecord(trimmed);
      if (obj === null) {
        return {};
      }
      const keys: Array<string> = Object.keys(obj);
      for (let i: number = 0; i < keys.length; i++) {
        const rawKey: string = keys[i];
        const rawVal: Object | undefined = obj[rawKey];
        if (typeof rawVal === 'string' || typeof rawVal === 'number' || typeof rawVal === 'boolean') {
          AiModelCapabilitiesResolver.putValidatedHeader(outMap, lowerToKey, rawKey, String(rawVal));
        }
      }
      return AiModelCapabilitiesResolver.mapToRecord(outMap);
    }

    const lines: Array<string> = rawOrMap.split('\n');
    for (let i: number = 0; i < lines.length; i++) {
      let line: string = lines[i];
      if (line.endsWith('\r')) {
        line = line.substring(0, line.length - 1);
      }
      if (line.trim().length === 0) {
        continue;
      }
      const colon: number = line.indexOf(':');
      if (colon <= 0) {
        continue;
      }
      const key: string = line.substring(0, colon);
      const value: string = line.substring(colon + 1);
      AiModelCapabilitiesResolver.putValidatedHeader(outMap, lowerToKey, key, value);
    }
    return AiModelCapabilitiesResolver.mapToRecord(outMap);
  }

  public static validateAndSanitizeCustomHeaders(
    headers: Record<string, string> | undefined
  ): Record<string, string> {
    if (headers === undefined) {
      return {};
    }
    const outMap: Map<string, string> = new Map<string, string>();
    const lowerToKey: Map<string, string> = new Map<string, string>();
    const keys: Array<string> = Object.keys(headers);
    for (let i: number = 0; i < keys.length; i++) {
      const rawKey: string = keys[i];
      const rawVal: string | undefined = headers[rawKey];
      if (rawVal !== undefined) {
        AiModelCapabilitiesResolver.putValidatedHeader(outMap, lowerToKey, rawKey, rawVal);
      }
    }
    return AiModelCapabilitiesResolver.mapToRecord(outMap);
  }

  public static findInvalidCustomHeaderLines(rawText: string): Array<string> {
    const trimmed: string = rawText.trim();
    if (trimmed.length === 0) {
      return [];
    }
    if (trimmed.startsWith('{')) {
      const obj: Record<string, Object> | null = JsonFieldReader.parseRecord(trimmed);
      if (obj === null) {
        return [trimmed];
      }
      const invalid: Array<string> = [];
      const keys: Array<string> = Object.keys(obj);
      for (let i: number = 0; i < keys.length; i++) {
        const rawKey: string = keys[i];
        const rawVal: Object | undefined = obj[rawKey];
        const valStr: string | null = (typeof rawVal === 'string' || typeof rawVal === 'number' || typeof rawVal === 'boolean')
          ? String(rawVal)
          : null;
        if (
          valStr === null ||
          !AiModelCapabilitiesResolver.isValidCustomHeaderName(rawKey) ||
          !AiModelCapabilitiesResolver.isValidCustomHeaderValue(valStr.trim())
        ) {
          invalid.push(`${rawKey}: ${String(rawVal)}`);
        }
      }
      return invalid;
    }
    const invalid: Array<string> = [];
    const lines: Array<string> = rawText.split('\n');
    for (let i: number = 0; i < lines.length; i++) {
      let line: string = lines[i];
      if (line.endsWith('\r')) {
        line = line.substring(0, line.length - 1);
      }
      if (line.trim().length === 0) {
        continue;
      }
      const colon: number = line.indexOf(':');
      if (colon <= 0) {
        invalid.push(line.trim());
        continue;
      }
      const key: string = line.substring(0, colon).trim();
      const value: string = line.substring(colon + 1).trim();
      if (
        !AiModelCapabilitiesResolver.isValidCustomHeaderName(key) ||
        !AiModelCapabilitiesResolver.isValidCustomHeaderValue(value)
      ) {
        invalid.push(line.trim());
      }
    }
    return invalid;
  }

  public static formatCustomHeaders(headers: Record<string, string>): string {
    const keys: Array<string> = Object.keys(headers);
    if (keys.length === 0) {
      return '';
    }
    const lines: Array<string> = [];
    for (let i: number = 0; i < keys.length; i++) {
      const cleanKey: string = keys[i].trim();
      const cleanVal: string = (headers[keys[i]] ?? '').trim();
      if (
        AiModelCapabilitiesResolver.isValidCustomHeaderName(cleanKey) &&
        AiModelCapabilitiesResolver.isValidCustomHeaderValue(cleanVal)
      ) {
        lines.push(`${cleanKey}: ${cleanVal}`);
      }
    }
    return lines.join('\n');
  }

  public static applyValidatedCustomHeaders(
    targetHeaders: Record<string, string>,
    customHeaders: Record<string, string> | undefined
  ): AppliedCustomHeaderFlags {
    const flags: AppliedCustomHeaderFlags = {
      hasAuthorization: false,
      hasXApiKey: false,
      hasAnthropicVersion: false,
      hasXGoogApiKey: false
    };
    if (customHeaders === undefined) {
      return flags;
    }
    const cleanHeaders: Record<string, string> =
      AiModelCapabilitiesResolver.validateAndSanitizeCustomHeaders(customHeaders);
    const keys: Array<string> = Object.keys(cleanHeaders);
    for (let i: number = 0; i < keys.length; i++) {
      const cleanName: string = keys[i];
      const cleanValue: string = cleanHeaders[cleanName];
      const lower: string = cleanName.toLowerCase();
      if (lower === 'content-type') {
        continue;
      }
      if (!AiModelCapabilitiesResolver.isPrintableHeaderAscii(cleanValue)) {
        continue;
      }
      if (lower === 'authorization') {
        flags.hasAuthorization = true;
      } else if (lower === 'x-api-key') {
        flags.hasXApiKey = true;
      } else if (lower === 'anthropic-version') {
        flags.hasAnthropicVersion = true;
      } else if (lower === 'x-goog-api-key') {
        flags.hasXGoogApiKey = true;
      }
      targetHeaders[cleanName] = cleanValue;
    }
    return flags;
  }

  public static detectKeyEndpointMismatch(
    endpointUrl: string,
    apiKey: string
  ): AiKeyEndpointMismatch {
    const cleanKey: string = apiKey.trim();
    const rawEndpoint: string = endpointUrl.trim();
    if (cleanKey.length === 0 || rawEndpoint.length === 0) {
      return {
        severity: AiKeyEndpointMismatchSeverity.NONE,
        kind: AiKeyEndpointMismatchKind.NONE,
        suggestedEndpoint: ''
      };
    }

    const host: string = AiModelCapabilitiesResolver.extractNormalizedHost(rawEndpoint);
    if (host.length === 0) {
      return {
        severity: AiKeyEndpointMismatchSeverity.NONE,
        kind: AiKeyEndpointMismatchKind.NONE,
        suggestedEndpoint: ''
      };
    }

    const keyLower: string = cleanKey.toLowerCase();
    if (
      keyLower.startsWith('gsk_') &&
      !AiModelCapabilitiesResolver.isGroqHost(host) &&
      !AiModelCapabilitiesResolver.isLoopbackHost(host)
    ) {
      return {
        severity: AiKeyEndpointMismatchSeverity.WARNING,
        kind: AiKeyEndpointMismatchKind.GROQ_KEY_WITH_NON_GROQ_ENDPOINT,
        suggestedEndpoint: GROQ_OPENAI_ENDPOINT
      };
    }

    if (!AiModelCapabilitiesResolver.isDashScopeHost(host)) {
      return {
        severity: AiKeyEndpointMismatchSeverity.NONE,
        kind: AiKeyEndpointMismatchKind.NONE,
        suggestedEndpoint: ''
      };
    }

    const isPlanKey: boolean = keyLower.startsWith('sk-sp-');
    const isPlanHost: boolean = AiModelCapabilitiesResolver.isBailianPlanHost(host);
    if (isPlanKey && !isPlanHost) {
      return {
        severity: AiKeyEndpointMismatchSeverity.CRITICAL,
        kind: AiKeyEndpointMismatchKind.BAILIAN_CODING_KEY_WITH_STANDARD_ENDPOINT,
        suggestedEndpoint: BAILIAN_CODING_ENDPOINT
      };
    }
    if (!isPlanKey && keyLower.startsWith('sk-') && isPlanHost) {
      return {
        severity: AiKeyEndpointMismatchSeverity.CRITICAL,
        kind: AiKeyEndpointMismatchKind.BAILIAN_STANDARD_KEY_WITH_CODING_ENDPOINT,
        suggestedEndpoint: BAILIAN_STANDARD_ENDPOINT
      };
    }
    return {
      severity: AiKeyEndpointMismatchSeverity.NONE,
      kind: AiKeyEndpointMismatchKind.NONE,
      suggestedEndpoint: ''
    };
  }

  public static inferModelCapabilities(modelId: string): AiModelCapabilities {
    const cleanId: string = modelId.trim();
    if (cleanId.length === 0 || AiModelCapabilitiesResolver.isLikelyNonChatModelName(cleanId)) {
      return {
        modelId: cleanId,
        reasoningSupport: AiCapabilitySupport.UNKNOWN,
        visionSupport: AiCapabilitySupport.UNKNOWN,
        source: cleanId.length === 0 ? '' : 'heuristic'
      };
    }
    const normalized: string = AiModelCapabilitiesResolver.normalizeModelBasename(cleanId);
    const reasoning: AiCapabilitySupport = AiModelCapabilitiesResolver.matchesReasoningHeuristic(normalized)
      ? AiCapabilitySupport.SUPPORTED
      : AiCapabilitySupport.UNKNOWN;
    const vision: AiCapabilitySupport = AiModelCapabilitiesResolver.matchesVisionHeuristic(normalized)
      ? AiCapabilitySupport.SUPPORTED
      : AiCapabilitySupport.UNKNOWN;
    return {
      modelId: cleanId,
      reasoningSupport: reasoning,
      visionSupport: vision,
      source: 'heuristic'
    };
  }

  public static parseServerModelCapabilities(
    modelId: string,
    obj: Record<string, Object> | null
  ): AiModelCapabilities {
    const inferred: AiModelCapabilities = AiModelCapabilitiesResolver.inferModelCapabilities(modelId);
    if (obj === null) {
      return inferred;
    }

    let serverReasoning: AiCapabilitySupport = AiCapabilitySupport.UNKNOWN;
    let serverVision: AiCapabilitySupport = AiCapabilitySupport.UNKNOWN;

    const recordReasoning = (supported: boolean): void => {
      if (supported) {
        serverReasoning = AiCapabilitySupport.SUPPORTED;
      } else if (serverReasoning === AiCapabilitySupport.UNKNOWN) {
        serverReasoning = AiCapabilitySupport.UNSUPPORTED;
      }
    };

    const recordVision = (supported: boolean): void => {
      if (supported) {
        serverVision = AiCapabilitySupport.SUPPORTED;
      } else if (serverVision === AiCapabilitySupport.UNKNOWN) {
        serverVision = AiCapabilitySupport.UNSUPPORTED;
      }
    };

    const inspectReasoningValue = (value: Object | undefined): void => {
      if (value === undefined || value === null) {
        return;
      }
      if (typeof value === 'boolean') {
        recordReasoning(value);
        return;
      }
      const rec: Record<string, Object> | null = JsonFieldReader.asRecord(value);
      if (rec !== null) {
        if (rec['supported'] !== undefined && rec['supported'] !== null && typeof rec['supported'] === 'boolean') {
          recordReasoning(rec['supported'] as boolean);
        } else if (rec['enabled'] !== undefined && rec['enabled'] !== null && typeof rec['enabled'] === 'boolean') {
          recordReasoning(rec['enabled'] as boolean);
        } else {
          recordReasoning(true);
        }
      }
    };

    const inspectVisionValue = (value: Object | undefined): void => {
      if (value === undefined || value === null) {
        return;
      }
      if (typeof value === 'boolean') {
        recordVision(value);
        return;
      }
      const rec: Record<string, Object> | null = JsonFieldReader.asRecord(value);
      if (rec !== null) {
        if (rec['supported'] !== undefined && rec['supported'] !== null && typeof rec['supported'] === 'boolean') {
          recordVision(rec['supported'] as boolean);
        } else {
          recordVision(true);
        }
      }
    };

    const inspectModalitiesArray = (arr: Array<Object>): void => {
      if (arr.length === 0) {
        return;
      }
      let hasVision: boolean = false;
      for (let i: number = 0; i < arr.length; i++) {
        const m: string = typeof arr[i] === 'string' ? (arr[i] as string).trim().toLowerCase() : '';
        if (m === 'image' || m === 'vision') {
          hasVision = true;
          break;
        }
      }
      recordVision(hasVision);
    };

    const inspectEffortArray = (arr: Array<Object>): void => {
      if (arr.length === 0) {
        return;
      }
      let hasValid: boolean = false;
      for (let i: number = 0; i < arr.length; i++) {
        const e: string = typeof arr[i] === 'string' ? (arr[i] as string).trim().toLowerCase() : '';
        if (REASONING_EFFORT_WORDS.indexOf(e) >= 0) {
          hasValid = true;
          break;
        }
      }
      recordReasoning(hasValid);
    };

    const reasoningKeys: Array<string> = ['thinking', 'reasoning', 'reasoning_effort', 'supports_reasoning'];
    const visionKeys: Array<string> = ['vision', 'image_input', 'multimodal', 'supports_vision'];

    const capObj: Record<string, Object> | null = JsonFieldReader.obj(obj, 'capabilities');
    if (capObj !== null) {
      const supportsObj: Record<string, Object> | null = JsonFieldReader.obj(capObj, 'supports');
      if (supportsObj !== null) {
        for (let i: number = 0; i < reasoningKeys.length; i++) {
          const v: Object | undefined = supportsObj[reasoningKeys[i]];
          if (v !== undefined && v !== null) {
            inspectReasoningValue(v);
          }
        }
        const effArr: Array<Object> = JsonFieldReader.arr(supportsObj, 'reasoning_efforts');
        if (effArr.length > 0) {
          inspectEffortArray(effArr);
        }
        for (let i: number = 0; i < visionKeys.length; i++) {
          const v: Object | undefined = supportsObj[visionKeys[i]];
          if (v !== undefined && v !== null) {
            inspectVisionValue(v);
          }
        }
      }

      for (let i: number = 0; i < reasoningKeys.length; i++) {
        const v: Object | undefined = capObj[reasoningKeys[i]];
        if (v !== undefined && v !== null) {
          inspectReasoningValue(v);
        }
      }
      const capEffortKeys: Array<string> = ['reasoning_efforts', 'supported_reasoning_efforts'];
      for (let i: number = 0; i < capEffortKeys.length; i++) {
        const effArr: Array<Object> = JsonFieldReader.arr(capObj, capEffortKeys[i]);
        if (effArr.length > 0) {
          inspectEffortArray(effArr);
        }
      }
      for (let i: number = 0; i < visionKeys.length; i++) {
        const v: Object | undefined = capObj[visionKeys[i]];
        if (v !== undefined && v !== null) {
          inspectVisionValue(v);
        }
      }
      const modKeys: Array<string> = ['input_modalities', 'modalities'];
      for (let i: number = 0; i < modKeys.length; i++) {
        inspectModalitiesArray(JsonFieldReader.arr(capObj, modKeys[i]));
      }
    }

    const archObj: Record<string, Object> | null = JsonFieldReader.obj(obj, 'architecture');
    if (archObj !== null) {
      const archInputs: Array<Object> = JsonFieldReader.arr(archObj, 'input_modalities');
      if (archInputs.length > 0) {
        inspectModalitiesArray(archInputs);
      } else {
        const mod: string = JsonFieldReader.str(archObj, 'modality').trim().toLowerCase();
        if (mod.length > 0) {
          recordVision(mod.indexOf('image') >= 0 || mod.indexOf('vision') >= 0 || mod.indexOf('multimodal') >= 0);
        }
      }
    }

    inspectModalitiesArray(JsonFieldReader.arr(obj, 'input_modalities'));
    inspectModalitiesArray(JsonFieldReader.arr(obj, 'modalities'));

    const topVisionKeys: Array<string> = ['vision', 'supports_vision', 'multimodal'];
    for (let i: number = 0; i < topVisionKeys.length; i++) {
      const v: Object | undefined = obj[topVisionKeys[i]];
      if (v !== undefined && v !== null) {
        inspectVisionValue(v);
      }
    }

    const supportedParams: Array<Object> = JsonFieldReader.arr(obj, 'supported_parameters');
    if (supportedParams.length > 0) {
      let hasReasoningParam: boolean = false;
      for (let i: number = 0; i < supportedParams.length; i++) {
        const p: string = typeof supportedParams[i] === 'string'
          ? (supportedParams[i] as string).trim().toLowerCase()
          : '';
        if (p === 'reasoning' || p === 'reasoning_effort' || p === 'include_reasoning') {
          hasReasoningParam = true;
          break;
        }
      }
      recordReasoning(hasReasoningParam);
    }

    const topEffortKeys: Array<string> = ['supported_reasoning_efforts', 'reasoning_efforts'];
    for (let i: number = 0; i < topEffortKeys.length; i++) {
      const arr: Array<Object> = JsonFieldReader.arr(obj, topEffortKeys[i]);
      if (arr.length > 0) {
        inspectEffortArray(arr);
      }
    }

    const topReasonKeys: Array<string> = ['supports_reasoning', 'reasoning', 'thinking'];
    for (let i: number = 0; i < topReasonKeys.length; i++) {
      const v: Object | undefined = obj[topReasonKeys[i]];
      if (v !== undefined && v !== null) {
        inspectReasoningValue(v);
      }
    }

    const hasServerInfo: boolean =
      serverReasoning !== AiCapabilitySupport.UNKNOWN || serverVision !== AiCapabilitySupport.UNKNOWN;
    return {
      modelId: modelId.trim(),
      reasoningSupport: serverReasoning !== AiCapabilitySupport.UNKNOWN
        ? serverReasoning
        : inferred.reasoningSupport,
      visionSupport: serverVision !== AiCapabilitySupport.UNKNOWN
        ? serverVision
        : inferred.visionSupport,
      source: hasServerInfo ? 'server' : 'heuristic'
    };
  }

  public static suggestedSpeechModelsForEndpoint(
    endpoint: string,
    fetchedSpeechModels: Array<string> = []
  ): Array<string> {
    const seen: Set<string> = new Set<string>();
    const out: Array<string> = [];
    const appendModel = (raw: string): void => {
      const clean: string = raw.trim();
      if (clean.length > 0 && !seen.has(clean)) {
        seen.add(clean);
        out.push(clean);
      }
    };

    for (let i: number = 0; i < fetchedSpeechModels.length; i++) {
      appendModel(fetchedSpeechModels[i]);
    }

    const parsedHost: string = AiModelCapabilitiesResolver.extractNormalizedHost(endpoint);
    let builtIn: Array<string>;
    if (parsedHost === 'groq.com' || parsedHost.endsWith('.groq.com')) {
      builtIn = ['whisper-large-v3-turbo', 'whisper-large-v3'];
    } else if (parsedHost === 'openai.com' || parsedHost.endsWith('.openai.com')) {
      builtIn = ['gpt-4o-mini-transcribe', 'gpt-4o-transcribe', 'whisper-1'];
    } else if (
      parsedHost === 'siliconflow.cn' ||
      parsedHost.endsWith('.siliconflow.cn') ||
      parsedHost === 'siliconflow.com' ||
      parsedHost.endsWith('.siliconflow.com')
    ) {
      builtIn = ['FunAudioLLM/SenseVoiceSmall', 'TeleAI/TeleSpeechASR'];
    } else if (
      parsedHost === 'bigmodel.cn' ||
      parsedHost.endsWith('.bigmodel.cn') ||
      parsedHost === 'z.ai' ||
      parsedHost.endsWith('.z.ai') ||
      parsedHost.indexOf('zhipu') >= 0
    ) {
      builtIn = ['glm-asr-2512'];
    } else if (AiModelCapabilitiesResolver.isDashScopeHost(parsedHost)) {
      builtIn = ['qwen3-asr-flash', 'qwen3-asr-flash-realtime', 'paraformer-realtime-v2'];
    } else {
      builtIn = [
        'whisper-1',
        'gpt-4o-mini-transcribe',
        'glm-asr-2512',
        'FunAudioLLM/SenseVoiceSmall',
        'whisper-large-v3-turbo'
      ];
    }

    for (let i: number = 0; i < builtIn.length; i++) {
      appendModel(builtIn[i]);
    }
    return out;
  }

  public static isDashScopeHost(host: string): boolean {
    const clean: string = host.trim().toLowerCase();
    return (
      clean === 'dashscope.aliyuncs.com' ||
      clean === 'dashscope-intl.aliyuncs.com' ||
      clean === 'qianwenaiapi.com' ||
      clean.endsWith('.dashscope.aliyuncs.com') ||
      clean.endsWith('.dashscope-intl.aliyuncs.com') ||
      clean.endsWith('.maas.aliyuncs.com') ||
      clean.endsWith('.qianwenaiapi.com')
    );
  }

  public static isBailianPlanHost(host: string): boolean {
    const clean: string = host.trim().toLowerCase();
    return (
      AiModelCapabilitiesResolver.isDashScopeHost(clean) &&
      (
        clean.startsWith('token-plan.') ||
        clean.indexOf('.token-plan.') >= 0 ||
        clean.startsWith('coding.') ||
        clean.startsWith('coding-intl.') ||
        clean.indexOf('.coding.') >= 0 ||
        clean.indexOf('.coding-intl.') >= 0
      )
    );
  }

  public static isStandardDashScopeHost(host: string): boolean {
    return AiModelCapabilitiesResolver.isDashScopeHost(host) && !AiModelCapabilitiesResolver.isBailianPlanHost(host);
  }

  public static isVolcengineArkHost(host: string): boolean {
    const clean: string = host.trim().toLowerCase();
    return (
      clean === 'volces.com' ||
      clean.endsWith('.volces.com') ||
      clean.endsWith('.volcengine.com') ||
      clean.endsWith('.bytedance.com')
    );
  }

  public static isGroqHost(host: string): boolean {
    const clean: string = host.trim().toLowerCase();
    return clean === 'groq.com' || clean.endsWith('.groq.com');
  }

  public static isGeminiXHighThinkingModelId(modelId: string): boolean {
    const norm: string = AiModelCapabilitiesResolver.normalizeModelBasename(modelId);
    return (
      norm === 'gemini-4-neon' ||
      norm.startsWith('gemini-4-neon-') ||
      norm === 'gemini-4-hydrogen' ||
      norm.startsWith('gemini-4-hydrogen-')
    );
  }

  public static extractNormalizedHost(endpoint: string): string {
    const raw: string = endpoint.trim();
    if (raw.length === 0) {
      return '';
    }
    const schemeIdx: number = raw.indexOf('://');
    let authority: string = schemeIdx >= 0 ? raw.substring(schemeIdx + 3) : raw;
    const slashIdx: number = authority.indexOf('/');
    if (slashIdx >= 0) {
      authority = authority.substring(0, slashIdx);
    }
    const qIdx: number = authority.indexOf('?');
    if (qIdx >= 0) {
      authority = authority.substring(0, qIdx);
    }
    const hIdx: number = authority.indexOf('#');
    if (hIdx >= 0) {
      authority = authority.substring(0, hIdx);
    }
    const atIdx: number = authority.lastIndexOf('@');
    if (atIdx >= 0) {
      authority = authority.substring(atIdx + 1);
    }
    if (authority.startsWith('[')) {
      const closeIdx: number = authority.indexOf(']');
      if (closeIdx >= 0) {
        return authority.substring(0, closeIdx + 1).trim().toLowerCase();
      }
      return authority.trim().toLowerCase();
    }
    const colonIdx: number = authority.indexOf(':');
    const hostPart: string = colonIdx >= 0 ? authority.substring(0, colonIdx) : authority;
    return hostPart.trim().toLowerCase();
  }

  private static putValidatedHeader(
    outMap: Map<string, string>,
    lowerToKey: Map<string, string>,
    rawKey: string,
    rawValue: string
  ): void {
    const key: string = rawKey.trim();
    const value: string = rawValue.trim();
    if (
      !AiModelCapabilitiesResolver.isValidCustomHeaderName(key) ||
      !AiModelCapabilitiesResolver.isValidCustomHeaderValue(value)
    ) {
      return;
    }
    const keyLower: string = key.toLowerCase();
    const prevKey: string | undefined = lowerToKey.get(keyLower);
    if (prevKey !== undefined && prevKey !== key) {
      outMap.delete(prevKey);
    }
    lowerToKey.set(keyLower, key);
    outMap.set(key, value);
  }

  private static mapToRecord(outMap: Map<string, string>): Record<string, string> {
    const rec: Record<string, string> = {};
    outMap.forEach((v: string, k: string): void => {
      rec[k] = v;
    });
    return rec;
  }

  private static isRfc7230TokenChar(code: number): boolean {
    if ((code >= 0x30 && code <= 0x39) || (code >= 0x41 && code <= 0x5a) || (code >= 0x61 && code <= 0x7a)) {
      return true;
    }
    return RFC7230_EXTRA_SYMBOLS.indexOf(String.fromCharCode(code)) >= 0;
  }

  private static isPrintableHeaderAscii(value: string): boolean {
    for (let i: number = 0; i < value.length; i++) {
      const code: number = value.charCodeAt(i);
      if (code !== 0x09 && (code < 0x20 || code > 0x7e)) {
        return false;
      }
    }
    return true;
  }

  private static isIpv4Loopback(host: string): boolean {
    const parts: Array<string> = host.split('.');
    if (parts.length !== 4) {
      return false;
    }
    for (let idx: number = 0; idx < 4; idx++) {
      const part: string = parts[idx];
      if (part.length === 0 || !/^[0-9]+$/.test(part)) {
        return false;
      }
      const octet: number = Number(part);
      if (!Number.isInteger(octet) || octet < 0 || octet > 255) {
        return false;
      }
      if (idx === 0 && octet !== 127) {
        return false;
      }
    }
    return true;
  }

  private static isIpv6Loopback(raw: string): boolean {
    let clean: string = raw.trim().toLowerCase();
    if (clean.length === 0 || clean.indexOf(':') < 0 || clean.indexOf(':::') >= 0) {
      return false;
    }
    for (let i: number = 0; i < clean.length; i++) {
      const ch: string = clean.charAt(i);
      const isHex: boolean = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
      if (!isHex && ch !== ':' && ch !== '.') {
        return false;
      }
    }
    const doubleColonIdx: number = clean.indexOf('::');
    if (doubleColonIdx >= 0 && clean.indexOf('::', doubleColonIdx + 2) >= 0) {
      return false;
    }

    let leftSegs: Array<string> = [];
    let rightSegs: Array<string> = [];
    if (doubleColonIdx >= 0) {
      const leftStr: string = clean.substring(0, doubleColonIdx);
      const rightStr: string = clean.substring(doubleColonIdx + 2);
      if (leftStr.indexOf('.') >= 0) {
        return false;
      }
      leftSegs = leftStr.length > 0 ? leftStr.split(':') : [];
      rightSegs = rightStr.length > 0 ? rightStr.split(':') : [];
    } else {
      leftSegs = clean.split(':');
    }

    const hextets: Array<number> = [0, 0, 0, 0, 0, 0, 0, 0];
    let leftCount: number = 0;
    for (let i: number = 0; i < leftSegs.length; i++) {
      const seg: string = leftSegs[i];
      if (seg.indexOf('.') >= 0) {
        if (doubleColonIdx >= 0 || i !== leftSegs.length - 1) {
          return false;
        }
        const ipv4Pair: Array<number> | null = AiModelCapabilitiesResolver.parseIpv4TailHextets(seg);
        if (ipv4Pair === null || leftCount + 2 !== 8) {
          return false;
        }
        hextets[leftCount] = ipv4Pair[0];
        hextets[leftCount + 1] = ipv4Pair[1];
        leftCount += 2;
      } else {
        const val: number = AiModelCapabilitiesResolver.parseIpv6Hextet(seg);
        if (val < 0 || leftCount >= 8) {
          return false;
        }
        hextets[leftCount] = val;
        leftCount++;
      }
    }

    const rightVals: Array<number> = [];
    for (let i: number = 0; i < rightSegs.length; i++) {
      const seg: string = rightSegs[i];
      if (seg.indexOf('.') >= 0) {
        if (i !== rightSegs.length - 1) {
          return false;
        }
        const ipv4Pair: Array<number> | null = AiModelCapabilitiesResolver.parseIpv4TailHextets(seg);
        if (ipv4Pair === null) {
          return false;
        }
        rightVals.push(ipv4Pair[0]);
        rightVals.push(ipv4Pair[1]);
      } else {
        const val: number = AiModelCapabilitiesResolver.parseIpv6Hextet(seg);
        if (val < 0) {
          return false;
        }
        rightVals.push(val);
      }
    }

    if (doubleColonIdx >= 0) {
      if (leftCount + rightVals.length >= 8) {
        return false;
      }
      const rightStart: number = 8 - rightVals.length;
      for (let i: number = 0; i < rightVals.length; i++) {
        hextets[rightStart + i] = rightVals[i];
      }
    } else if (leftCount !== 8) {
      return false;
    }

    const isAllZeroPrefix: boolean =
      hextets[0] === 0 &&
      hextets[1] === 0 &&
      hextets[2] === 0 &&
      hextets[3] === 0 &&
      hextets[4] === 0;
    if (!isAllZeroPrefix) {
      return false;
    }
    if (hextets[5] === 0 && hextets[6] === 0 && hextets[7] === 1) {
      return true;
    }
    if (hextets[5] === 0xffff && ((hextets[6] >> 8) & 0xff) === 127) {
      return true;
    }
    return false;
  }

  private static parseIpv6Hextet(seg: string): number {
    if (seg.length === 0 || seg.length > 4 || !/^[0-9a-f]+$/.test(seg)) {
      return -1;
    }
    return Number.parseInt(seg, 16);
  }

  private static parseIpv4TailHextets(seg: string): Array<number> | null {
    const parts: Array<string> = seg.split('.');
    if (parts.length !== 4) {
      return null;
    }
    const octets: Array<number> = [];
    for (let i: number = 0; i < 4; i++) {
      const part: string = parts[i];
      if (part.length === 0 || !/^[0-9]+$/.test(part)) {
        return null;
      }
      const val: number = Number(part);
      if (!Number.isInteger(val) || val < 0 || val > 255) {
        return null;
      }
      octets.push(val);
    }
    return [((octets[0] << 8) | octets[1]) & 0xffff, ((octets[2] << 8) | octets[3]) & 0xffff];
  }

  private static isValidPortString(portStr: string): boolean {
    if (portStr.length === 0 || portStr.length > 5 || !/^[0-9]+$/.test(portStr)) {
      return false;
    }
    const port: number = Number(portStr);
    return Number.isInteger(port) && port >= 1 && port <= 65535;
  }

  private static parseEndpointUrlParts(rawUrl: string): ParsedEndpointUrlParts | null {
    const trimmed: string = rawUrl.trim();
    if (trimmed.length === 0 || trimmed.length > MAX_ENDPOINT_URL_LEN || trimmed.indexOf('\\') >= 0) {
      return null;
    }
    for (let i: number = 0; i < trimmed.length; i++) {
      const code: number = trimmed.charCodeAt(i);
      if (code <= 0x20 || code === 0x7f) {
        return null;
      }
    }
    const schemeSep: number = trimmed.indexOf('://');
    if (schemeSep <= 0) {
      return null;
    }
    const scheme: string = trimmed.substring(0, schemeSep).toLowerCase();
    const afterScheme: number = schemeSep + 3;
    const hashIdx: number = trimmed.indexOf('#', afterScheme);
    const hasFragment: boolean = hashIdx >= 0;
    const noFrag: string = hasFragment ? trimmed.substring(0, hashIdx) : trimmed;
    const qIdx: number = noFrag.indexOf('?', afterScheme);
    const hasQuery: boolean = qIdx >= 0;
    const noQuery: string = hasQuery ? noFrag.substring(0, qIdx) : noFrag;
    const query: string = hasQuery ? noFrag.substring(qIdx + 1) : '';
    const slashIdx: number = noQuery.indexOf('/', afterScheme);
    const authority: string = slashIdx >= 0 ? noQuery.substring(afterScheme, slashIdx) : noQuery.substring(afterScheme);
    if (authority.length === 0) {
      return null;
    }
    const hasUserInfo: boolean = authority.indexOf('@') >= 0;
    if (hasUserInfo) {
      return {
        scheme: scheme,
        origin: '',
        host: '',
        port: '',
        path: '/',
        query: query,
        hasQuery: hasQuery,
        hasFragment: hasFragment,
        hasUserInfo: true
      };
    }

    let host: string = '';
    let port: string = '';
    if (authority.startsWith('[')) {
      const closeIdx: number = authority.indexOf(']');
      if (closeIdx <= 1) {
        return null;
      }
      host = authority.substring(0, closeIdx + 1).toLowerCase();
      const rest: string = authority.substring(closeIdx + 1);
      if (rest.length > 0) {
        if (!rest.startsWith(':') || !AiModelCapabilitiesResolver.isValidPortString(rest.substring(1))) {
          return null;
        }
        port = rest.substring(1);
      }
    } else {
      const colonIdx: number = authority.indexOf(':');
      if (colonIdx >= 0) {
        if (authority.indexOf(':', colonIdx + 1) >= 0) {
          return null;
        }
        host = authority.substring(0, colonIdx).toLowerCase();
        port = authority.substring(colonIdx + 1);
        if (host.length === 0 || !AiModelCapabilitiesResolver.isValidPortString(port)) {
          return null;
        }
      } else {
        host = authority.toLowerCase();
      }
    }
    if (host.length === 0 || host.indexOf(']') >= 0 && !host.startsWith('[')) {
      return null;
    }
    const rawPath: string = slashIdx >= 0 ? noQuery.substring(slashIdx) : '/';
    const origin: string = `${scheme}://${authority}`;
    return {
      scheme: scheme,
      origin: origin,
      host: host,
      port: port,
      path: rawPath.length > 0 ? rawPath : '/',
      query: query,
      hasQuery: hasQuery,
      hasFragment: hasFragment,
      hasUserInfo: false
    };
  }

  private static hasSafeSpeechQueryString(rawQuery: string): boolean {
    if (rawQuery.length === 0) {
      return true;
    }
    if (rawQuery.indexOf('#') >= 0) {
      return false;
    }
    const pairs: Array<string> = rawQuery.split('&');
    for (let i: number = 0; i < pairs.length; i++) {
      const pair: string = pairs[i];
      if (pair.length === 0) {
        continue;
      }
      const eqIdx: number = pair.indexOf('=');
      const rawKey: string = eqIdx >= 0 ? pair.substring(0, eqIdx) : pair;
      const rawVal: string = eqIdx >= 0 ? pair.substring(eqIdx + 1) : '';
      let decodedKey: string = rawKey;
      let decodedVal: string = rawVal;
      try {
        decodedKey = decodeURIComponent(rawKey);
        decodedVal = decodeURIComponent(rawVal);
      } catch (err) {
        CohavoraLogger.debug(CAP_LOG_TAG, 'isValidSpeechQuery.decode', CohavoraLogger.formatSafeError(err as Object));
        return false;
      }
      const keyLower: string = decodedKey.trim().toLowerCase();
      const valTrimmed: string = decodedVal.trim();
      if (keyLower.length === 0 || SENSITIVE_SPEECH_QUERY_PARAMS.indexOf(keyLower) >= 0) {
        return false;
      }
      const valLower: string = valTrimmed.toLowerCase();
      if (
        valTrimmed.length >= 12 &&
        (
          valLower.startsWith('sk-') ||
          valLower.startsWith('sk_') ||
          valLower.startsWith('gsk_') ||
          valLower.startsWith('xai-') ||
          valTrimmed.startsWith('AIza') ||
          valLower.startsWith('sutkn_')
        )
      ) {
        return false;
      }
    }
    return true;
  }

  private static endsWithVersionSegment(path: string): boolean {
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

  private static parseNormalizedHttpEndpoint(
    endpoint: string,
    stripModelsSuffix: boolean
  ): ParsedEndpointUrlParts {
    const parsed: ParsedEndpointUrlParts | null = AiModelCapabilitiesResolver.parseEndpointUrlParts(endpoint);
    if (
      parsed === null ||
      parsed.hasUserInfo ||
      parsed.hasFragment ||
      parsed.hasQuery ||
      (parsed.scheme !== 'https' && !(parsed.scheme === 'http' && AiModelCapabilitiesResolver.isLoopbackHost(parsed.host))) ||
      !SafeAiHttpHelper.hasSafePath(parsed.path)
    ) {
      throw new Error('HTTPS or loopback HTTP endpoint without embedded credentials, query, or fragment is required.');
    }
    let path: string = parsed.path;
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
    if (
      (parsed.host === 'groq.com' || parsed.host.endsWith('.groq.com')) &&
      (path === '/' || path.toLowerCase() === '/openai')
    ) {
      path = '/openai/v1';
    }
    return {
      scheme: parsed.scheme,
      origin: parsed.origin,
      host: parsed.host,
      port: parsed.port,
      path: path,
      query: '',
      hasQuery: false,
      hasFragment: false,
      hasUserInfo: false
    };
  }

  private static resolveGeminiModelsUrl(endpoint: string): string {
    const parsed: ParsedEndpointUrlParts | null = AiModelCapabilitiesResolver.parseEndpointUrlParts(endpoint);
    if (parsed === null || parsed.hasUserInfo || parsed.hasFragment) {
      throw new Error('HTTPS or loopback HTTP endpoint without embedded credentials, unexpected query, or fragment is required.');
    }
    if (parsed.scheme !== 'https' && !(parsed.scheme === 'http' && AiModelCapabilitiesResolver.isLoopbackHost(parsed.host))) {
      throw new Error('HTTPS or loopback HTTP endpoint without embedded credentials, unexpected query, or fragment is required.');
    }
    let path: string = parsed.path;
    while (path.length > 1 && path.endsWith('/')) {
      path = path.substring(0, path.length - 1);
    }
    const lowerPath: string = path.toLowerCase();
    if (parsed.hasQuery) {
      if (!lowerPath.endsWith(':streamgeneratecontent') || parsed.query !== 'alt=sse') {
        throw new Error('HTTPS or loopback HTTP endpoint without embedded credentials, unexpected query, or fragment is required.');
      }
    }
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
    return `${parsed.origin}${path}`;
  }

  private static normalizeModelBasename(modelId: string): string {
    let norm: string = modelId.trim().toLowerCase();
    const slash: number = norm.lastIndexOf('/');
    if (slash >= 0 && slash + 1 < norm.length) {
      norm = norm.substring(slash + 1);
    }
    if (norm.startsWith('cmaas-')) {
      norm = norm.substring(6);
    }
    return norm;
  }

  public static isNonChatModel(
    modelId: string,
    obj: Record<string, Object> | null = null
  ): boolean {
    let norm: string = modelId.trim().toLowerCase();
    if (norm.length > 0) {
      const slash: number = norm.lastIndexOf('/');
      if (slash >= 0 && slash + 1 < norm.length) {
        norm = norm.substring(slash + 1);
      }
      if (
        norm.indexOf('embedding') >= 0 ||
        norm.indexOf('embed') >= 0 ||
        norm.indexOf('rerank') >= 0 ||
        norm.startsWith('bge-') ||
        norm.indexOf('moderation') >= 0
      ) {
        return true;
      }
      if (
        norm.endsWith('-image') ||
        norm.indexOf('-image-') >= 0 ||
        norm.startsWith('gpt-image') ||
        norm.startsWith('wanx') ||
        norm.startsWith('wan2.') ||
        norm.startsWith('z-image') ||
        norm.indexOf('dall-e') >= 0 ||
        norm.startsWith('cogview') ||
        norm.startsWith('seedream') ||
        norm.indexOf('imagen') >= 0 ||
        norm === 'veo' ||
        norm.startsWith('veo-') ||
        norm === 'lyria' ||
        norm.startsWith('lyria-')
      ) {
        return true;
      }
      if (
        norm === 'aqa' ||
        norm.startsWith('gemini-live') ||
        (norm.startsWith('gemini-') && (norm.endsWith('-live') || norm.indexOf('-live-') >= 0)) ||
        norm.startsWith('deep-research-')
      ) {
        return true;
      }
      if (
        TTS_TOKEN_REGEX.test(norm) ||
        norm.startsWith('tts') ||
        norm.endsWith('-asr') ||
        norm.indexOf('-asr-') >= 0 ||
        norm.startsWith('asr-') ||
        norm.startsWith('fun-asr') ||
        norm.startsWith('cosyvoice') ||
        norm.startsWith('paraformer') ||
        norm.startsWith('sensevoice') ||
        norm.startsWith('scribe_') ||
        norm.startsWith('scribe-') ||
        norm.startsWith('eleven_') ||
        norm === 'telespeechasr' ||
        norm.startsWith('telespeechasr-') ||
        norm.startsWith('telespeech-asr') ||
        norm.indexOf('speech') >= 0 ||
        norm.indexOf('whisper') >= 0 ||
        norm.indexOf('transcrib') >= 0 ||
        norm.startsWith('qwen3-asr') ||
        norm.indexOf('-realtime') >= 0 ||
        norm.indexOf('_realtime') >= 0 ||
        norm.indexOf('-s2s-') >= 0 ||
        norm === 'qwen-audio' ||
        norm.startsWith('qwen-audio-') ||
        norm === 'qwen2-audio' ||
        norm.startsWith('qwen2-audio-')
      ) {
        return true;
      }
      if (
        norm.endsWith('-ocr') ||
        norm.indexOf('-ocr-') >= 0 ||
        norm.indexOf('-livetranslate') >= 0 ||
        norm.startsWith('qwen-mt-')
      ) {
        return true;
      }
    }

    if (obj !== null) {
      const capObj: Record<string, Object> | null = JsonFieldReader.obj(obj, 'capabilities');
      if (capObj !== null) {
        const capType: string = JsonFieldReader.str(capObj, 'type').trim().toLowerCase();
        if (capType.length > 0 && capType !== 'chat') {
          return true;
        }
      }
      const genMethods: Array<Object> = JsonFieldReader.arr(obj, 'supportedGenerationMethods');
      if (genMethods.length > 0) {
        let supportsGenerateContent: boolean = false;
        for (let i: number = 0; i < genMethods.length; i++) {
          const method: string = typeof genMethods[i] === 'string' ? (genMethods[i] as string).trim().toLowerCase() : '';
          if (method === 'generatecontent') {
            supportsGenerateContent = true;
            break;
          }
        }
        if (!supportsGenerateContent) {
          return true;
        }
      }
      const archObj: Record<string, Object> | null = JsonFieldReader.obj(obj, 'architecture');
      let inputMods: Array<Object> = archObj !== null ? JsonFieldReader.arr(archObj, 'input_modalities') : [];
      if (inputMods.length === 0) {
        inputMods = JsonFieldReader.arr(obj, 'input_modalities');
      }
      if (inputMods.length === 0) {
        inputMods = JsonFieldReader.arr(obj, 'modalities');
      }
      if (inputMods.length > 0) {
        let hasText: boolean = false;
        for (let i: number = 0; i < inputMods.length; i++) {
          const mod: string = typeof inputMods[i] === 'string' ? (inputMods[i] as string).trim().toLowerCase() : '';
          if (mod === 'text') {
            hasText = true;
            break;
          }
        }
        if (!hasText) {
          return true;
        }
      }
    }
    return false;
  }

  private static isLikelyNonChatModelName(modelId: string): boolean {
    return AiModelCapabilitiesResolver.isNonChatModel(modelId, null);
  }

  private static matchesReasoningHeuristic(norm: string): boolean {
    if (
      norm === 'o1' || norm.startsWith('o1-') ||
      norm === 'o3' || norm.startsWith('o3-') ||
      norm === 'o4' || norm.startsWith('o4-') ||
      norm.startsWith('codex-') ||
      norm.startsWith('gpt-5') ||
      norm.startsWith('gpt-6')
    ) {
      return true;
    }
    if (
      norm.indexOf('deepseek-r1') >= 0 ||
      norm.indexOf('deepseek-reasoner') >= 0 ||
      norm.indexOf('deepseek-v3.2-think') >= 0 ||
      norm.startsWith('deepseek-v4')
    ) {
      return true;
    }
    if (norm.startsWith('qwen3') || norm.startsWith('qwq') || norm.startsWith('qvq')) {
      return true;
    }
    if (
      norm.startsWith('gemini-') &&
      (
        norm.indexOf('gemini-2.5') >= 0 ||
        norm.indexOf('gemini-3') >= 0 ||
        norm.indexOf('gemini-4') >= 0 ||
        norm.indexOf('thinking') >= 0
      )
    ) {
      return true;
    }
    if (
      norm.startsWith('claude-') &&
      (
        norm.indexOf('thinking') >= 0 ||
        norm.indexOf('3-7') >= 0 ||
        norm.indexOf('3.7') >= 0 ||
        norm.indexOf('-4') >= 0 ||
        norm.indexOf('4-') >= 0 ||
        norm.indexOf('4.') >= 0 ||
        norm.indexOf('-5') >= 0 ||
        norm.indexOf('5.') >= 0
      )
    ) {
      return true;
    }
    return (
      norm.startsWith('grok-3') ||
      norm.startsWith('grok-4') ||
      norm.indexOf('thinking') >= 0 ||
      norm.indexOf('reasoner') >= 0 ||
      norm.indexOf('glm-z1') >= 0 ||
      norm.startsWith('glm-4.5') ||
      norm.startsWith('glm-4.6') ||
      norm.startsWith('glm-4.7') ||
      norm.startsWith('glm-5') ||
      norm.startsWith('kimi-k2.5') ||
      norm.startsWith('kimi-k2.6') ||
      norm.startsWith('kimi-k2.7') ||
      norm.startsWith('kimi-k2.8') ||
      norm.startsWith('kimi-k3') ||
      norm.startsWith('doubao-seed-') ||
      norm.startsWith('minimax-m2.') ||
      norm.startsWith('minimax-m3') ||
      norm.startsWith('step-3.') ||
      norm.startsWith('step-5') ||
      norm.startsWith('mimo-v2.') ||
      norm.startsWith('ling-3.')
    );
  }

  private static matchesVisionHeuristic(norm: string): boolean {
    if (
      norm.indexOf('-vl') >= 0 ||
      norm.indexOf('_vl') >= 0 ||
      norm.startsWith('vl-') ||
      norm.indexOf('vision') >= 0 ||
      norm.indexOf('omni') >= 0 ||
      norm.indexOf('multimodal') >= 0 ||
      norm.indexOf('pixtral') >= 0 ||
      norm.indexOf('llava') >= 0 ||
      norm.indexOf('minicpm-v') >= 0 ||
      norm.indexOf('internvl') >= 0 ||
      norm.indexOf('molmo') >= 0 ||
      norm.startsWith('qvq')
    ) {
      return true;
    }
    if (
      norm.startsWith('gpt-4o') ||
      norm.startsWith('chatgpt-4o') ||
      norm.startsWith('gpt-4-turbo') ||
      norm.startsWith('gpt-4.1') ||
      norm.startsWith('gpt-4.5') ||
      norm.startsWith('gpt-5') ||
      norm.startsWith('gpt-6') ||
      norm === 'o1' ||
      (norm.startsWith('o1-') && !norm.startsWith('o1-mini') && !norm.startsWith('o1-preview')) ||
      norm === 'o3' ||
      (norm.startsWith('o3-') && !norm.startsWith('o3-mini')) ||
      norm === 'o4' ||
      norm.startsWith('o4-')
    ) {
      return true;
    }
    if (norm.startsWith('gemini')) {
      return true;
    }
    if (
      norm.startsWith('claude-3') ||
      norm.startsWith('claude-4') ||
      norm.startsWith('claude-5') ||
      norm.startsWith('claude-sonnet-4') ||
      norm.startsWith('claude-opus-4') ||
      norm.startsWith('claude-haiku-4')
    ) {
      return true;
    }
    return (
      norm.startsWith('glm-4v') ||
      norm.startsWith('glm-4.1v') ||
      norm.startsWith('glm-4.5v') ||
      norm.startsWith('glm-4.6v') ||
      norm.startsWith('glm-5v') ||
      norm.startsWith('qwen-vl') ||
      norm.startsWith('qwen2-vl') ||
      norm.startsWith('qwen2.5-vl') ||
      norm.startsWith('qwen3-vl') ||
      norm.startsWith('kimi-vl') ||
      norm.startsWith('kimi-latest') ||
      norm.startsWith('kimi-k2.5') ||
      norm.startsWith('kimi-k3') ||
      norm.startsWith('step-1v') ||
      norm.startsWith('step-1o') ||
      norm.startsWith('step-3') ||
      norm.startsWith('doubao-seed-') ||
      norm.startsWith('grok-4')
    );
  }
}

export function parseCustomHeaders(
  rawOrMap: string | Record<string, string> | undefined
): Record<string, string> {
  return AiModelCapabilitiesResolver.parseCustomHeaders(rawOrMap);
}

export function validateAndSanitizeCustomHeaders(
  headers: Record<string, string> | undefined
): Record<string, string> {
  return AiModelCapabilitiesResolver.validateAndSanitizeCustomHeaders(headers);
}

export function findInvalidCustomHeaderLines(raw: string): Array<string> {
  return AiModelCapabilitiesResolver.findInvalidCustomHeaderLines(raw);
}

export function detectKeyEndpointMismatch(
  endpointUrl: string,
  apiKey: string
): AiKeyEndpointMismatch {
  return AiModelCapabilitiesResolver.detectKeyEndpointMismatch(endpointUrl, apiKey);
}

export function suggestedSpeechModelsForEndpoint(
  endpoint: string,
  fetchedSpeechModels: Array<string> = []
): Array<string> {
  return AiModelCapabilitiesResolver.suggestedSpeechModelsForEndpoint(endpoint, fetchedSpeechModels);
}

export function isNonChatModel(
  modelId: string,
  obj: Record<string, Object> | null = null
): boolean {
  return AiModelCapabilitiesResolver.isNonChatModel(modelId, obj);
}

export function isAllowedSpeechEndpointUri(
  uri: string,
  allowCleartextHttp: boolean = false
): boolean {
  return AiModelCapabilitiesResolver.isAllowedSpeechEndpointUri(uri, allowCleartextHttp);
}

export function toHttpEquivalentUriString(uri: string): string {
  return AiModelCapabilitiesResolver.toHttpEquivalentUriString(uri);
}

export function isSameSpeechOrigin(a: string, b: string): boolean {
  return AiModelCapabilitiesResolver.isSameSpeechOrigin(a, b);
}

export function resolveSpeechChatCompletionsUrl(endpointUrl: string): string {
  return AiModelCapabilitiesResolver.resolveSpeechChatCompletionsUrl(endpointUrl);
}

export function resolveDashScopeMultimodalGenerationUrl(endpointUrl: string): string {
  return AiModelCapabilitiesResolver.resolveDashScopeMultimodalGenerationUrl(endpointUrl);
}

export function resolveModelsUrlWithProtocol(
  endpointUrl: string,
  protocol: AiProtocolDialect,
  apiKey?: string
): string {
  return AiModelCapabilitiesResolver.resolveModelsUrlWithProtocol(endpointUrl, protocol, apiKey);
}

// Unused import prevention if JSON needed by external callers
const _unusedJsonCheck: string = typeof JSON.stringify === 'function' ? '' : '';
void _unusedJsonCheck;
