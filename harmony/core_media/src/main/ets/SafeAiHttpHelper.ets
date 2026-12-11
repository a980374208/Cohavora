// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { http } from '@kit.NetworkKit';
import { deviceInfo } from '@kit.BasicServicesKit';
import { util } from '@kit.ArkTS';
import { CohavoraLogger } from 'core_kernel';
import { JsonFieldReader } from 'core_network';

const LOG_TAG: string = 'SafeAiHttpHelper';

const MAX_URL_LEN: number = 2048;

const SENSITIVE_QUERY_KEYS: Array<string> = [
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

const SAFE_INT_QUERY_KEYS: Array<string> = [
  'page',
  'limit',
  'pagesize',
  'page_size',
  'offset'
];

const SAFE_TOKEN_QUERY_KEYS: Array<string> = [
  'pagetoken',
  'page_token',
  'after_id',
  'before_id',
  'cursor'
];

/**
 * Shared hardened HTTP helper for AI endpoints and Whisper transcription:
 * validates authority/scheme (allowing HTTPS and explicit loopback HTTP), allows only
 * non-credential query parameters (such as Gemini ?alt=sse), blocks redirects via
 * headersReceive + API 23 maxRedirects = 0, disables system proxy, and supports both
 * buffered and UTF-8 streaming HTTP requests.
 */
export class SafeAiHttpHelper {
  public static isLoopbackHost(rawHost: string): boolean {
    let clean: string = rawHost.trim().toLowerCase();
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
    if (SafeAiHttpHelper.isIpv4Loopback(clean)) {
      return true;
    }
    return clean === '::1' || clean === '0:0:0:0:0:0:0:1';
  }

  public static isLoopbackHttpUrl(
    rawUrl: string,
    allowQuery?: (query: string) => boolean
  ): boolean {
    const trimmed: string = rawUrl.trim();
    if (!SafeAiHttpHelper.hasSafeUrlCharacters(trimmed)) {
      return false;
    }
    if (!trimmed.toLowerCase().startsWith('http://')) {
      return false;
    }
    const authority: string = SafeAiHttpHelper.extractAuthority(trimmed, 7);
    if (authority.length === 0 || authority.indexOf('@') >= 0) {
      return false;
    }
    const host: string = SafeAiHttpHelper.extractValidatedHost(authority);
    if (host.length === 0) {
      return false;
    }
    if (!SafeAiHttpHelper.isStrictLoopbackAuthorityHost(host)) {
      return false;
    }
    return SafeAiHttpHelper.validatePathAndQuery(trimmed, 7, allowQuery);
  }

  public static isSafeQueryString(
    rawQuery: string,
    allowQuery?: (query: string) => boolean
  ): boolean {
    if (rawQuery.length === 0) {
      return true;
    }
    if (rawQuery.indexOf('#') >= 0 || !SafeAiHttpHelper.hasSafeUrlCharacters(rawQuery)) {
      return false;
    }
    const pairs: Array<string> = rawQuery.split('&');
    for (let i: number = 0; i < pairs.length; i++) {
      const pair: string = pairs[i];
      if (pair.length === 0) {
        return false;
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
        CohavoraLogger.debug(LOG_TAG, 'validateQuery.decode', CohavoraLogger.formatSafeError(err as Object));
        return false;
      }
      const keyLower: string = decodedKey.trim().toLowerCase();
      const valTrimmed: string = decodedVal.trim();
      if (keyLower.length === 0) {
        return false;
      }
      if (SENSITIVE_QUERY_KEYS.indexOf(keyLower) >= 0) {
        return false;
      }
      if (SafeAiHttpHelper.looksLikeApiKey(valTrimmed)) {
        return false;
      }
    }

    if (allowQuery !== undefined) {
      return allowQuery(rawQuery);
    }

    for (let i: number = 0; i < pairs.length; i++) {
      const pair: string = pairs[i];
      const eqIdx: number = pair.indexOf('=');
      const keyLower: string = (eqIdx >= 0 ? pair.substring(0, eqIdx) : pair).trim().toLowerCase();
      const valRaw: string = eqIdx >= 0 ? pair.substring(eqIdx + 1).trim() : '';
      if (keyLower === 'alt') {
        const altLower: string = valRaw.toLowerCase();
        if (altLower !== 'sse' && altLower !== 'json') {
          return false;
        }
        continue;
      }
      if (SAFE_INT_QUERY_KEYS.indexOf(keyLower) >= 0) {
        if (valRaw.length === 0 || !/^[0-9]{1,10}$/.test(valRaw)) {
          return false;
        }
        continue;
      }
      if (SAFE_TOKEN_QUERY_KEYS.indexOf(keyLower) >= 0) {
        if (valRaw.length === 0 || valRaw.length > 256 || !/^[A-Za-z0-9._~%-]+$/.test(valRaw)) {
          return false;
        }
        continue;
      }
      return false;
    }
    return true;
  }

  public static isSafeHttpUrl(
    rawUrl: string,
    requireHttps: boolean = true,
    allowQuery?: (query: string) => boolean
  ): boolean {
    const trimmed: string = rawUrl.trim();
    if (!SafeAiHttpHelper.hasSafeUrlCharacters(trimmed)) {
      return false;
    }
    if (trimmed.indexOf('#') >= 0) {
      return false;
    }
    const lower: string = trimmed.toLowerCase();
    if (lower.startsWith('https://')) {
      const authority: string = SafeAiHttpHelper.extractAuthority(trimmed, 8);
      if (authority.length === 0 || authority.indexOf('@') >= 0) {
        return false;
      }
      if (SafeAiHttpHelper.extractValidatedHost(authority).length === 0) {
        return false;
      }
      return SafeAiHttpHelper.validatePathAndQuery(trimmed, 8, allowQuery);
    }
    if (lower.startsWith('http://')) {
      if (requireHttps) {
        return SafeAiHttpHelper.isLoopbackHttpUrl(trimmed, allowQuery);
      }
      const authority: string = SafeAiHttpHelper.extractAuthority(trimmed, 7);
      if (authority.length === 0 || authority.indexOf('@') >= 0) {
        return false;
      }
      if (SafeAiHttpHelper.extractValidatedHost(authority).length === 0) {
        return false;
      }
      return SafeAiHttpHelper.validatePathAndQuery(trimmed, 7, allowQuery);
    }
    return false;
  }

  public static hasSafePath(rawPath: string): boolean {
    let current: string = rawPath;
    for (let depth: number = 0; depth < 6; depth++) {
      const lower: string = current.toLowerCase();
      if (lower.indexOf('%2f') >= 0 || lower.indexOf('%5c') >= 0 || current.indexOf('\\') >= 0) {
        return false;
      }
      const segments: Array<string> = current.split('/');
      for (let i: number = 0; i < segments.length; i++) {
        let decodedSeg: string = segments[i];
        try {
          decodedSeg = decodeURIComponent(segments[i]);
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'validatePathSeg.decode', CohavoraLogger.formatSafeError(err as Object));
          return false;
        }
        if (decodedSeg === '.' || decodedSeg === '..' || decodedSeg.indexOf('/') >= 0 || decodedSeg.indexOf('\\') >= 0) {
          return false;
        }
      }
      let nextDecoded: string = current;
      try {
        nextDecoded = decodeURIComponent(current);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'validatePath.decode', CohavoraLogger.formatSafeError(err as Object));
        return false;
      }
      if (nextDecoded === current) {
        return true;
      }
      if (nextDecoded.length >= current.length) {
        return false;
      }
      current = nextDecoded;
    }
    return false;
  }

  public static async request(
    url: string,
    options: http.HttpRequestOptions,
    requireHttps: boolean = true,
    onHandle?: (req: http.HttpRequest | null) => void,
    allowQuery?: (query: string) => boolean
  ): Promise<http.HttpResponse> {
    if (!SafeAiHttpHelper.isSafeHttpUrl(url, requireHttps, allowQuery)) {
      throw new Error('Blocked unsafe AI/Speech endpoint URL.');
    }

    const req: http.HttpRequest = http.createHttp();
    onHandle?.(req);

    let redirectBlocked: boolean = false;
    let redirectCode: number = 0;
    const onHeadersReceive = (headersObj: Object): void => {
      const rec: Record<string, Object> | null = SafeAiHttpHelper.parseHeadersRecord(headersObj);
      if (rec !== null) {
        if (SafeAiHttpHelper.hasRedirectLocation(rec)) {
          redirectBlocked = true;
          try {
            req.destroy();
          } catch (err) {
            CohavoraLogger.debug(LOG_TAG, 'request.redirectLocationDestroy', CohavoraLogger.formatSafeError(err as Object));
          }
          return;
        }
        const statusFromHeader: number = SafeAiHttpHelper.extractStatusFromHeaders(rec);
        if (statusFromHeader >= 300 && statusFromHeader < 400) {
          redirectBlocked = true;
          redirectCode = statusFromHeader;
          try {
            req.destroy();
          } catch (err) {
            CohavoraLogger.debug(LOG_TAG, 'request.redirectStatusDestroy', CohavoraLogger.formatSafeError(err as Object));
          }
        }
      }
    };

    const opts: http.HttpRequestOptions = SafeAiHttpHelper.buildHardenedOptions(options);
    req.on('headersReceive', onHeadersReceive);
    try {
      const resp: http.HttpResponse = await req.request(url, opts);
      if (redirectBlocked || (resp.responseCode >= 300 && resp.responseCode < 400)) {
        const codeLabel: number = resp.responseCode > 0 ? resp.responseCode : redirectCode;
        throw new Error(`HTTP redirects are blocked for security (HTTP ${codeLabel}).`);
      }
      return resp;
    } catch (err) {
      if (redirectBlocked) {
        const codeLabel: string = redirectCode > 0 ? String(redirectCode) : '3xx';
        throw new Error(`HTTP redirects are blocked for security (HTTP ${codeLabel}).`);
      }
      throw err instanceof Error ? err : new Error(String(err));
    } finally {
      try {
        req.off('headersReceive', onHeadersReceive);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'request.offHeaders', CohavoraLogger.formatSafeError(err as Object));
      }
      onHandle?.(null);
      try {
        req.destroy();
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'request.finallyDestroy', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  public static async requestStream(
    url: string,
    options: http.HttpRequestOptions,
    onChunk: (chunk: string) => void,
    requireHttps: boolean = true,
    onHandle?: (req: http.HttpRequest | null) => void,
    onStatusAndHeaders?: (statusCode: number, headers: Record<string, Object>) => void,
    allowQuery?: (query: string) => boolean
  ): Promise<number> {
    if (!SafeAiHttpHelper.isSafeHttpUrl(url, requireHttps, allowQuery)) {
      throw new Error('Blocked unsafe AI/Speech endpoint URL.');
    }

    const req: http.HttpRequest = http.createHttp();
    onHandle?.(req);

    const decoder: util.TextDecoder = util.TextDecoder.create('utf-8', { ignoreBOM: true });
    let redirectBlocked: boolean = false;
    let redirectCode: number = 0;
    let headerStatusCode: number = 0;
    let latestHeaders: Record<string, Object> = {};
    let flushedDecoder: boolean = false;

    const onHeadersReceive = (headersObj: Object): void => {
      const rec: Record<string, Object> | null = SafeAiHttpHelper.parseHeadersRecord(headersObj);
      if (rec !== null) {
        latestHeaders = rec;
        if (SafeAiHttpHelper.hasRedirectLocation(rec)) {
          redirectBlocked = true;
          try {
            req.destroy();
          } catch (err) {
            CohavoraLogger.debug(LOG_TAG, 'requestStream.redirectLocationDestroy', CohavoraLogger.formatSafeError(err as Object));
          }
          return;
        }
        const parsedStatus: number = SafeAiHttpHelper.extractStatusFromHeaders(rec);
        if (parsedStatus >= 300 && parsedStatus < 400) {
          redirectBlocked = true;
          redirectCode = parsedStatus;
          try {
            req.destroy();
          } catch (err) {
            CohavoraLogger.debug(LOG_TAG, 'requestStream.redirectStatusDestroy', CohavoraLogger.formatSafeError(err as Object));
          }
          return;
        }
        headerStatusCode = parsedStatus;
        onStatusAndHeaders?.(parsedStatus, rec);
      }
    };

    const onDataReceive = (buf: ArrayBuffer): void => {
      if (redirectBlocked || buf.byteLength === 0) {
        return;
      }
      const chunkText: string = decoder.decodeToString(new Uint8Array(buf), { stream: true });
      if (chunkText.length > 0) {
        onChunk(chunkText);
      }
    };

    const onDataEnd = (): void => {
      if (redirectBlocked || flushedDecoder) {
        return;
      }
      flushedDecoder = true;
      const tail: string = decoder.decodeToString(new Uint8Array(0), { stream: false });
      if (tail.length > 0) {
        onChunk(tail);
      }
    };

    const opts: http.HttpRequestOptions = SafeAiHttpHelper.buildHardenedOptions(options);
    req.on('headersReceive', onHeadersReceive);
    req.on('dataReceive', onDataReceive);
    req.on('dataEnd', onDataEnd);

    try {
      const responseCode: number = await req.requestInStream(url, opts);
      if (!flushedDecoder && !redirectBlocked) {
        flushedDecoder = true;
        const tail: string = decoder.decodeToString(new Uint8Array(0), { stream: false });
        if (tail.length > 0) {
          onChunk(tail);
        }
      }
      if (redirectBlocked || (responseCode >= 300 && responseCode < 400)) {
        const codeLabel: number = responseCode > 0 ? responseCode : redirectCode;
        throw new Error(`HTTP redirects are blocked for security (HTTP ${codeLabel}).`);
      }
      if (headerStatusCode !== responseCode) {
        onStatusAndHeaders?.(responseCode, latestHeaders);
      }
      return responseCode;
    } catch (err) {
      if (redirectBlocked) {
        const codeLabel: string = redirectCode > 0 ? String(redirectCode) : '3xx';
        throw new Error(`HTTP redirects are blocked for security (HTTP ${codeLabel}).`);
      }
      throw err instanceof Error ? err : new Error(String(err));
    } finally {
      try {
        req.off('headersReceive', onHeadersReceive);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'requestStream.offHeaders', CohavoraLogger.formatSafeError(err as Object));
      }
      try {
        req.off('dataReceive', onDataReceive);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'requestStream.offData', CohavoraLogger.formatSafeError(err as Object));
      }
      try {
        req.off('dataEnd', onDataEnd);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'requestStream.offEnd', CohavoraLogger.formatSafeError(err as Object));
      }
      onHandle?.(null);
      try {
        req.destroy();
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'requestStream.finallyDestroy', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  private static buildHardenedOptions(options: http.HttpRequestOptions): http.HttpRequestOptions {
    const opts: http.HttpRequestOptions = {
      method: options.method,
      header: options.header,
      extraData: options.extraData,
      multiFormDataList: options.multiFormDataList,
      expectDataType: options.expectDataType,
      usingCache: options.usingCache !== undefined ? options.usingCache : false,
      connectTimeout: options.connectTimeout,
      readTimeout: options.readTimeout,
      usingProxy: false
    };
    if (deviceInfo.sdkApiVersion >= 23) {
      opts.maxRedirects = 0;
    }
    if (deviceInfo.sdkApiVersion >= 26) {
      opts.reuseConnections = true;
    }
    return opts;
  }

  private static parseHeadersRecord(headersObj: Object): Record<string, Object> | null {
    const direct: Record<string, Object> | null = JsonFieldReader.asRecord(headersObj);
    if (direct !== null) {
      return direct;
    }
    if (typeof headersObj === 'string') {
      return JsonFieldReader.parseRecord(headersObj);
    }
    return null;
  }

  private static hasRedirectLocation(rec: Record<string, Object>): boolean {
    const keys: Array<string> = Object.keys(rec);
    for (let i: number = 0; i < keys.length; i++) {
      const k: string = keys[i];
      if (k.toLowerCase() === 'location') {
        const val: Object | undefined = rec[k];
        if (val !== undefined && val !== null && String(val).trim().length > 0) {
          return true;
        }
      }
    }
    return false;
  }

  private static extractStatusFromHeaders(rec: Record<string, Object>): number {
    const keys: Array<string> = Object.keys(rec);
    for (let i: number = 0; i < keys.length; i++) {
      const k: string = keys[i];
      const kl: string = k.toLowerCase();
      if (kl === ':status') {
        const n: number = Number(rec[k]);
        if (Number.isInteger(n) && n >= 100 && n <= 599) {
          return n;
        }
      } else if (kl === 'status-line') {
        const line: string = String(rec[k] ?? '').trim();
        const match: RegExpMatchArray | null = line.match(/^HTTP\/[0-9.]+\s+([0-9]{3})\b/i);
        if (match !== null && match.length >= 2) {
          const parsed: number = Number(match[1]);
          if (Number.isInteger(parsed) && parsed >= 100 && parsed <= 599) {
            return parsed;
          }
        }
      }
    }
    return 0;
  }

  private static hasSafeUrlCharacters(text: string): boolean {
    if (text.length === 0 || text.length > MAX_URL_LEN || text.indexOf('\\') >= 0) {
      return false;
    }
    for (let i: number = 0; i < text.length; i++) {
      const code: number = text.charCodeAt(i);
      if (code <= 0x20 || code === 0x7f) {
        return false;
      }
    }
    return true;
  }

  private static extractAuthority(url: string, prefixLen: number): string {
    const slashIdx: number = url.indexOf('/', prefixLen);
    const queryIdx: number = url.indexOf('?', prefixLen);
    const hashIdx: number = url.indexOf('#', prefixLen);
    let endIdx: number = url.length;
    if (slashIdx >= 0 && slashIdx < endIdx) {
      endIdx = slashIdx;
    }
    if (queryIdx >= 0 && queryIdx < endIdx) {
      endIdx = queryIdx;
    }
    if (hashIdx >= 0 && hashIdx < endIdx) {
      endIdx = hashIdx;
    }
    return url.substring(prefixLen, endIdx);
  }

  private static extractValidatedHost(authority: string): string {
    if (authority.length === 0 || authority.indexOf('@') >= 0) {
      return '';
    }
    if (authority.startsWith('[')) {
      const closeIdx: number = authority.indexOf(']');
      if (closeIdx <= 1) {
        return '';
      }
      const inner: string = authority.substring(1, closeIdx);
      const rest: string = authority.substring(closeIdx + 1);
      if (rest.length > 0) {
        if (!rest.startsWith(':') || !SafeAiHttpHelper.isValidPortString(rest.substring(1))) {
          return '';
        }
      }
      return inner;
    }
    const colonIdx: number = authority.indexOf(':');
    if (colonIdx >= 0) {
      if (authority.indexOf(':', colonIdx + 1) >= 0) {
        return '';
      }
      const host: string = authority.substring(0, colonIdx);
      const portStr: string = authority.substring(colonIdx + 1);
      if (host.length === 0 || !SafeAiHttpHelper.isValidPortString(portStr)) {
        return '';
      }
      return host;
    }
    return authority;
  }

  private static isValidPortString(portStr: string): boolean {
    if (portStr.length === 0 || portStr.length > 5 || !/^[0-9]+$/.test(portStr)) {
      return false;
    }
    const port: number = Number(portStr);
    return Number.isInteger(port) && port >= 1 && port <= 65535;
  }

  private static isStrictLoopbackAuthorityHost(host: string): boolean {
    const clean: string = host.trim().toLowerCase();
    if (clean === 'localhost') {
      return true;
    }
    if (clean === '::1' || clean === '0:0:0:0:0:0:0:1') {
      return true;
    }
    return SafeAiHttpHelper.isIpv4Loopback(clean);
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

  private static validatePathAndQuery(
    url: string,
    prefixLen: number,
    allowQuery?: (query: string) => boolean
  ): boolean {
    const slashIdx: number = url.indexOf('/', prefixLen);
    const queryIdx: number = url.indexOf('?', prefixLen);
    const rawPath: string = slashIdx >= 0
      ? (queryIdx > slashIdx ? url.substring(slashIdx, queryIdx) : url.substring(slashIdx))
      : '/';
    if (!SafeAiHttpHelper.hasSafePath(rawPath)) {
      return false;
    }
    if (queryIdx >= 0) {
      const rawQuery: string = url.substring(queryIdx + 1);
      if (!SafeAiHttpHelper.isSafeQueryString(rawQuery, allowQuery)) {
        return false;
      }
    }
    return true;
  }

  private static looksLikeApiKey(val: string): boolean {
    if (val.length < 12) {
      return false;
    }
    const lower: string = val.toLowerCase();
    return (
      lower.startsWith('sk-') ||
      lower.startsWith('sk_') ||
      lower.startsWith('gsk_') ||
      lower.startsWith('xai-') ||
      val.startsWith('AIza') ||
      lower.startsWith('sutkn_')
    );
  }
}
