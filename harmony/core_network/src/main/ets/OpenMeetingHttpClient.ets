// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { rcp } from '@kit.RemoteCommunicationKit';
import { JSON, util } from '@kit.ArkTS';
import { BusinessError, deviceInfo } from '@kit.BasicServicesKit';
import { fileIo as fs } from '@kit.CoreFileKit';
import { cert } from '@kit.DeviceCertificateKit';
import { BusinessNativeBridge, CohavoraLogger } from 'core_kernel';
import {
  ActiveSessionInfo,
  AuthSession,
  ChannelMessage,
  ChannelMessagePage,
  CreateGuildInviteResult,
  DeleteGuildRoleResult,
  DmMessagePage,
  DmSendResult,
  DmThread,
  GuildBan,
  GuildChannel,
  GuildMember,
  GuildSnapshot,
  JoinVoiceCredentials,
  OpenMeetingErrorFormatter,
  RefreshTokenResult,
  SetGuildPrefPatch,
  SetGuildPrefResult,
  UpdateGuildPatch,
  UploadedMediaInfo,
  UpsertGuildRoleInput,
  UpsertGuildRoleResult,
  VoiceMemberState,
  isLocalOnlyGuestAuthSession,
  setActiveMediaServerBaseUrl
} from 'core_model';
import { AuthRequestPolicy, CredentialRejection, CredentialRejectionV2 } from './AuthRequestPolicy';
import { AgentStatusResult, AgentTokenResult, JsonFieldReader, OpenMeetingJsonParsers } from './OpenMeetingJsonParsers';
import { OpenMeetingEndpoints } from './OpenMeetingEndpoints';
import { SafeLogRedactor } from './SafeLogRedactor';
import { ServiceEndpointEvaluation, ServiceEndpointPolicy } from './ServiceEndpointPolicy';

const RCP_ERR_SESSION_CLOSED: number = 1007900993;
const SYSTEM_CA_FILES: Array<string> = [
  '/etc/ssl/certs/cacert.pem',
  '/etc/ssl/certs/ca-certificates.crt'
];
const USER_CA_DIRS: Array<string> = [
  '/data/certificates/user_cacerts/0',
  '/data/certificates/user_cacerts'
];
const MAX_USER_CA_FILES: number = 64;
const MAX_SINGLE_CERT_BYTES: number = 256 * 1024;
const MAX_MERGED_CA_BUNDLE_BYTES: number = 4 * 1024 * 1024;
let mergedCaTmpSeq: number = 0;
const USER_CA_CACHE_TTL_MS: number = 30000;
const IPV4_REGEX: RegExp = /^\d{1,3}(?:\.\d{1,3}){3}$/;

export interface InviteKeySignal {
  step: string;
  message: string;
  proof: string;
}

interface DerTlv {
  tag: number;
  valueStart: number;
  valueEnd: number;
  nextOffset: number;
}

export class HttpApiResult<T> {
  public readonly ok: boolean;
  public readonly data: T | null;
  public readonly errCode: number;
  public readonly errMsg: string;
  public readonly httpStatus: number;
  public readonly operationId: string;

  private constructor(
    ok: boolean,
    data: T | null,
    errCode: number,
    errMsg: string,
    httpStatus: number,
    operationId: string
  ) {
    this.ok = ok;
    this.data = data;
    this.errCode = errCode;
    this.errMsg = errMsg;
    this.httpStatus = httpStatus;
    this.operationId = operationId;
  }

  public static success<T>(data: T, operationId: string, httpStatus: number = 200): HttpApiResult<T> {
    return new HttpApiResult<T>(true, data, 0, '', httpStatus, operationId);
  }

  public static failure<T>(
    errCode: number,
    errMsg: string,
    operationId: string,
    httpStatus: number = 0
  ): HttpApiResult<T> {
    return new HttpApiResult<T>(false, null, errCode, errMsg, httpStatus, operationId);
  }
}

export type TokenExpiredHandler = (authRevision: number) => void;
export type CredentialRejectedHandler = (authRevision: number, rejection: CredentialRejection) => void;
export type CredentialRejectedV2Handler = (authRevision: number, rejection: CredentialRejectionV2) => void;

export enum TokenRefreshStatus {
  REFRESHED = 'refreshed',
  TRANSIENT_FAILURE = 'transient_failure',
  TERMINAL_FAILURE = 'terminal_failure'
}

export interface TokenRefreshOutcome {
  status: TokenRefreshStatus;
  newToken: string;
}

export type TokenRefreshNeededHandler = (failedToken: string) => Promise<TokenRefreshOutcome>;

interface SinglePostOutcome<T> {
  result: HttpApiResult<T>;
  transientPreResponse: boolean;
}

/**
 * Cohavora business REST & SSE client built on @kit.RemoteCommunicationKit long-lived rcp.Session pool.
 * - Defaults proxy: 'no-proxy' for direct LAN/IP access and autoRedirect: false
 * - Enforces TLS 1.2 ~ 1.3 and bridges user-installed CAs cleanly when trustUserCa is enabled
 * - Injects operationID (UUID) + token headers via Business C ABI policy
 * - Guards async auth mutations via monotonic authRevision
 * - Rejects 3xx redirects and redacts logs with SafeLogRedactor
 */
export class OpenMeetingHttpClient {
  private static readonly MAX_RESPONSE_BODY_BYTES: number = 4 * 1024 * 1024;
  private baseUrl: string = '';
  private allowCleartext: boolean = false;
  private trustUserCa: boolean = false;
  private endpointEval: ServiceEndpointEvaluation = ServiceEndpointPolicy.evaluate('', false);
  private session: AuthSession | null = null;
  private rcpSession: rcp.Session | null = null;
  private cachedUserCaAnchors: Array<cert.X509TrustAnchor> | null = null;
  private cachedUserCaAtMs: number = 0;
  private authRevision: number = 0;
  private rejectedAtRevision: number = -1;
  private onTokenExpired: TokenExpiredHandler | null = null;
  private onCredentialRejected: CredentialRejectedHandler | null = null;
  private onCredentialRejectedV2: CredentialRejectedV2Handler | null = null;
  private onTokenRefreshNeeded: TokenRefreshNeededHandler | null = null;
  private readonly connectTimeoutMs: number = 10000;
  private readonly readTimeoutMs: number = 15000;
  private readonly utf8Decoder: util.TextDecoder = util.TextDecoder.create('utf-8', { ignoreBOM: true });
  private readonly utf8Encoder: util.TextEncoder = new util.TextEncoder('utf-8');

  constructor(
    onTokenExpired: TokenExpiredHandler | null = null,
    onCredentialRejected: CredentialRejectedHandler | null = null
  ) {
    this.onTokenExpired = onTokenExpired;
    this.onCredentialRejected = onCredentialRejected;
  }

  public setTokenRefreshHandler(handler: TokenRefreshNeededHandler | null): void {
    this.onTokenRefreshNeeded = handler;
  }

  public setCredentialRejectedV2Handler(handler: CredentialRejectedV2Handler | null): void {
    this.onCredentialRejectedV2 = handler;
  }

  public setTrustUserCa(trust: boolean): void {
    if (this.trustUserCa === trust) {
      return;
    }
    this.trustUserCa = trust;
    if (!trust) {
      this.cachedUserCaAnchors = null;
      this.cachedUserCaAtMs = 0;
    }
    this.resetRcpSession();
  }

  public isTrustUserCa(): boolean {
    return this.trustUserCa;
  }

  public async buildMergedCaPemBundleAsync(destPath: string): Promise<string> {
    if (destPath.trim().length === 0) {
      return '';
    }
    const decoder: util.TextDecoder = util.TextDecoder.create('utf-8');
    const encoder: util.TextEncoder = new util.TextEncoder('utf-8');
    const b64: util.Base64Helper = new util.Base64Helper();
    const parts: Array<string> = [];
    let totalChars: number = 0;

    const appendPemText = (text: string): void => {
      const trimmed: string = text.trim();
      if (trimmed.length === 0 || totalChars + trimmed.length + 2 > MAX_MERGED_CA_BUNDLE_BYTES) {
        return;
      }
      parts.push(trimmed);
      totalChars += trimmed.length + 2;
    };

    for (let i: number = 0; i < SYSTEM_CA_FILES.length; i++) {
      const sysBytes: Uint8Array | null = await this.readCaFileBytesBounded(
        SYSTEM_CA_FILES[i],
        MAX_MERGED_CA_BUNDLE_BYTES
      );
      if (sysBytes !== null && sysBytes.byteLength > 0) {
        appendPemText(decoder.decodeToString(sysBytes));
        break;
      }
    }

    let userCertCount: number = 0;
    for (let dIdx: number = 0; dIdx < USER_CA_DIRS.length; dIdx++) {
      const dirPath: string = USER_CA_DIRS[dIdx];
      let names: Array<string> = [];
      try {
        names = await fs.listFile(dirPath);
      } catch (_dirErr) {
        continue;
      }
      for (let fIdx: number = 0; fIdx < names.length && userCertCount < MAX_USER_CA_FILES; fIdx++) {
        const entryName: string = names[fIdx];
        if (entryName.length === 0 || entryName.startsWith('.')) {
          continue;
        }
        const rawBytes: Uint8Array | null = await this.readCertFileBytes(`${dirPath}/${entryName}`);
        if (rawBytes === null || rawBytes.byteLength === 0) {
          continue;
        }
        const asText: string = decoder.decodeToString(rawBytes);
        if (asText.indexOf('-----BEGIN CERTIFICATE-----') >= 0) {
          appendPemText(asText);
          userCertCount += 1;
        } else {
          try {
            const encoded: string = b64.encodeToStringSync(rawBytes);
            if (encoded.length > 0) {
              const wrappedLines: Array<string> = ['-----BEGIN CERTIFICATE-----'];
              for (let off: number = 0; off < encoded.length; off += 64) {
                wrappedLines.push(encoded.slice(off, Math.min(encoded.length, off + 64)));
              }
              wrappedLines.push('-----END CERTIFICATE-----');
              appendPemText(wrappedLines.join('\n'));
              userCertCount += 1;
            }
          } catch (_b64Err) {
            continue;
          }
        }
      }
    }

    if (parts.length === 0) {
      return '';
    }
    const mergedPem: string = `${parts.join('\n')}\n`;
    const bytes: Uint8Array = encoder.encodeInto(mergedPem);
    const outBuf: ArrayBuffer = new ArrayBuffer(bytes.byteLength);
    new Uint8Array(outBuf).set(bytes);
    mergedCaTmpSeq += 1;
    const tmpPath: string = `${destPath}.${Date.now()}.${mergedCaTmpSeq}.tmp`;
    let outFile: fs.File | null = null;
    try {
      outFile = await fs.open(
        tmpPath,
        fs.OpenMode.READ_WRITE | fs.OpenMode.CREATE | fs.OpenMode.TRUNC
      );
      await fs.write(outFile.fd, outBuf);
      await fs.fsync(outFile.fd);
      await fs.close(outFile);
      outFile = null;
      await fs.rename(tmpPath, destPath);
      return destPath;
    } catch (writeErr) {
      CohavoraLogger.warn('OpenMeetingHttp', 'writeMergedCaBundle', writeErr as Object);
      if (outFile !== null) {
        try {
          await fs.close(outFile);
        } catch (_closeErr) {
        }
      }
      try {
        await fs.unlink(tmpPath);
      } catch (_unlinkErr) {
      }
      return '';
    }
  }

  private async readCaFileBytesBounded(path: string, maxBytes: number): Promise<Uint8Array | null> {
    let file: fs.File | null = null;
    try {
      const stat = await fs.stat(path);
      if (stat.size <= 0 || stat.size > maxBytes) {
        return null;
      }
      file = await fs.open(path, fs.OpenMode.READ_ONLY);
      const buf: ArrayBuffer = new ArrayBuffer(stat.size);
      const readLen: number = await fs.read(file.fd, buf);
      if (readLen <= 0) {
        return null;
      }
      return new Uint8Array(buf, 0, readLen);
    } catch (_err) {
      return null;
    } finally {
      if (file !== null) {
        try {
          await fs.close(file);
        } catch (_cErr) {
        }
      }
    }
  }

  public destroy(): void {
    this.resetRcpSession();
    this.cachedUserCaAnchors = null;
    this.cachedUserCaAtMs = 0;
  }

  public evictIdleConnections(): void {
    this.resetRcpSession();
  }

  private static delayMs(ms: number): Promise<void> {
    return new Promise<void>((resolve) => {
      setTimeout(() => {
        resolve();
      }, ms);
    });
  }

  private static isNonTransientRcpCode(code: number): boolean {
    return (
      code === 1007900001 ||
      code === 1007900003 ||
      code === 1007900035 ||
      code === 1007900060 ||
      code === 1007900077 ||
      code === 1007900090 ||
      code === 1007900201 ||
      code === 1007900401 ||
      code === 1007900992
    );
  }

  private resetRcpSession(): void {
    const existing: rcp.Session | null = this.rcpSession;
    this.rcpSession = null;
    if (existing !== null) {
      try {
        existing.close();
      } catch (err) {
        CohavoraLogger.warn('OpenMeetingHttp', 'closeRcpSession', err as Object);
      }
    }
  }

  private static parseIpv4Bytes(host: string): Uint8Array | null {
    const clean: string = host.trim();
    if (!IPV4_REGEX.test(clean)) {
      return null;
    }
    const parts: string[] = clean.split('.');
    if (parts.length !== 4) {
      return null;
    }
    const out: Uint8Array = new Uint8Array(4);
    for (let i: number = 0; i < 4; i++) {
      if (parts[i].length > 1 && parts[i].startsWith('0')) {
        return null;
      }
      const val: number = Number(parts[i]);
      if (!Number.isInteger(val) || val < 0 || val > 255) {
        return null;
      }
      out[i] = val;
    }
    return out;
  }

  private static parseIpv6Bytes(rawHost: string): Uint8Array | null {
    let clean: string = rawHost.trim().toLowerCase();
    if (clean.startsWith('[') && clean.endsWith(']')) {
      clean = clean.slice(1, clean.length - 1);
    }
    if (clean.length === 0 || clean.indexOf('%') >= 0 || clean.indexOf(':') < 0) {
      return null;
    }
    let ipv4Tail: Uint8Array | null = null;
    const lastColon: number = clean.lastIndexOf(':');
    if (lastColon >= 0 && clean.indexOf('.', lastColon) >= 0) {
      ipv4Tail = OpenMeetingHttpClient.parseIpv4Bytes(clean.slice(lastColon + 1));
      if (ipv4Tail === null) {
        return null;
      }
      clean = `${clean.slice(0, lastColon)}:0:0`;
    }
    const halves: string[] = clean.split('::');
    if (halves.length > 2) {
      return null;
    }
    const parseGroups = (segment: string): Array<number> | null => {
      if (segment.length === 0) {
        return [];
      }
      const parts: string[] = segment.split(':');
      const groups: Array<number> = [];
      for (let i: number = 0; i < parts.length; i++) {
        if (!/^[0-9a-f]{1,4}$/.test(parts[i])) {
          return null;
        }
        groups.push(Number.parseInt(parts[i], 16));
      }
      return groups;
    };
    const left: Array<number> | null = parseGroups(halves[0]);
    if (left === null) {
      return null;
    }
    let fullGroups: Array<number>;
    if (halves.length === 2) {
      const right: Array<number> | null = parseGroups(halves[1]);
      if (right === null) {
        return null;
      }
      const missing: number = 8 - (left.length + right.length);
      if (missing < 1) {
        return null;
      }
      fullGroups = [];
      for (let i: number = 0; i < left.length; i++) {
        fullGroups.push(left[i]);
      }
      for (let i: number = 0; i < missing; i++) {
        fullGroups.push(0);
      }
      for (let i: number = 0; i < right.length; i++) {
        fullGroups.push(right[i]);
      }
    } else {
      if (left.length !== 8) {
        return null;
      }
      fullGroups = left;
    }
    if (fullGroups.length !== 8) {
      return null;
    }
    const out: Uint8Array = new Uint8Array(16);
    for (let i: number = 0; i < 8; i++) {
      out[i * 2] = (fullGroups[i] >> 8) & 0xff;
      out[i * 2 + 1] = fullGroups[i] & 0xff;
    }
    if (ipv4Tail !== null) {
      out[12] = ipv4Tail[0];
      out[13] = ipv4Tail[1];
      out[14] = ipv4Tail[2];
      out[15] = ipv4Tail[3];
    }
    return out;
  }

  private static parseIpLiteralBytes(host: string): Uint8Array | null {
    return OpenMeetingHttpClient.parseIpv4Bytes(host) ?? OpenMeetingHttpClient.parseIpv6Bytes(host);
  }

  private static isIpLiteral(host: string): boolean {
    return OpenMeetingHttpClient.parseIpLiteralBytes(host) !== null;
  }

  private async readCertFileBytes(path: string): Promise<Uint8Array | null> {
    let file: fs.File | null = null;
    try {
      const stat = await fs.stat(path);
      if (stat.size <= 0 || stat.size > MAX_SINGLE_CERT_BYTES) {
        return null;
      }
      file = await fs.open(path, fs.OpenMode.READ_ONLY);
      const buf: ArrayBuffer = new ArrayBuffer(stat.size);
      const readLen: number = await fs.read(file.fd, buf);
      if (readLen <= 0) {
        return null;
      }
      return new Uint8Array(buf, 0, readLen);
    } catch (err) {
      CohavoraLogger.warn('OpenMeetingHttp', 'readCertFile', err as Object);
      return null;
    } finally {
      if (file !== null) {
        try {
          await fs.close(file);
        } catch (cErr) {
          CohavoraLogger.warn('OpenMeetingHttp', 'closeCertFile', cErr as Object);
        }
      }
    }
  }

  private async loadUserCaAnchors(): Promise<Array<cert.X509TrustAnchor>> {
    const now: number = Date.now();
    if (
      this.cachedUserCaAnchors !== null &&
      (now - this.cachedUserCaAtMs) < USER_CA_CACHE_TTL_MS
    ) {
      return this.cachedUserCaAnchors;
    }
    const anchors: Array<cert.X509TrustAnchor> = [];
    for (let dIdx: number = 0; dIdx < USER_CA_DIRS.length; dIdx++) {
      const dirPath: string = USER_CA_DIRS[dIdx];
      let names: Array<string> = [];
      try {
        names = await fs.listFile(dirPath);
      } catch (dirErr) {
        CohavoraLogger.debug(
          'OpenMeetingHttp',
          'listUserCaDir',
          CohavoraLogger.formatSafeError(dirErr as Object)
        );
        continue;
      }
      for (let fIdx: number = 0; fIdx < names.length && anchors.length < MAX_USER_CA_FILES; fIdx++) {
        const entryName: string = names[fIdx];
        if (entryName.length === 0 || entryName.startsWith('.')) {
          continue;
        }
        const rawBytes: Uint8Array | null = await this.readCertFileBytes(`${dirPath}/${entryName}`);
        if (rawBytes === null || rawBytes.byteLength === 0) {
          continue;
        }
        let parsedCert: cert.X509Cert | null = null;
        try {
          parsedCert = await cert.createX509Cert({
            data: rawBytes,
            encodingFormat: cert.EncodingFormat.FORMAT_PEM
          });
        } catch (_pemErr) {
          try {
            parsedCert = await cert.createX509Cert({
              data: rawBytes,
              encodingFormat: cert.EncodingFormat.FORMAT_DER
            });
          } catch (derErr) {
            CohavoraLogger.warn('OpenMeetingHttp', 'parseUserCaCert', derErr as Object);
            parsedCert = null;
          }
        }
        if (parsedCert !== null) {
          anchors.push({ CACert: parsedCert });
        }
      }
    }
    this.cachedUserCaAnchors = anchors;
    this.cachedUserCaAtMs = now;
    return anchors;
  }

  private static readDerTlv(buf: Uint8Array, offset: number, limit: number): DerTlv | null {
    if (offset >= limit) {
      return null;
    }
    const tag: number = buf[offset];
    if ((tag & 0x1f) === 0x1f) {
      return null;
    }
    if (offset + 1 >= limit) {
      return null;
    }
    const lenByte: number = buf[offset + 1];
    let len: number = 0;
    let valueStart: number = offset + 2;
    if ((lenByte & 0x80) === 0) {
      len = lenByte;
    } else {
      const octets: number = lenByte & 0x7f;
      if (octets === 0 || octets > 4 || offset + 2 + octets > limit) {
        return null;
      }
      valueStart = offset + 2 + octets;
      for (let i: number = 0; i < octets; i++) {
        len = (len * 256) + buf[offset + 2 + i];
      }
      if (octets === 1 && len < 0x80) {
        return null;
      }
      if (octets > 1 && buf[offset + 2] === 0) {
        return null;
      }
    }
    const valueEnd: number = valueStart + len;
    if (len < 0 || valueEnd > limit) {
      return null;
    }
    return { tag, valueStart, valueEnd, nextOffset: valueEnd };
  }

  private static extractDerSanIpBytes(der: Uint8Array): Array<Uint8Array> {
    const ips: Array<Uint8Array> = [];
    const certTlv: DerTlv | null = OpenMeetingHttpClient.readDerTlv(der, 0, der.length);
    if (certTlv === null || certTlv.tag !== 0x30) {
      return ips;
    }
    const tbsTlv: DerTlv | null = OpenMeetingHttpClient.readDerTlv(der, certTlv.valueStart, certTlv.valueEnd);
    if (tbsTlv === null || tbsTlv.tag !== 0x30) {
      return ips;
    }
    let pos: number = tbsTlv.valueStart;
    while (pos < tbsTlv.valueEnd) {
      const field: DerTlv | null = OpenMeetingHttpClient.readDerTlv(der, pos, tbsTlv.valueEnd);
      if (field === null) {
        break;
      }
      pos = field.nextOffset;
      if (field.tag !== 0xa3) {
        continue;
      }
      const extSeq: DerTlv | null = OpenMeetingHttpClient.readDerTlv(der, field.valueStart, field.valueEnd);
      if (extSeq === null || extSeq.tag !== 0x30) {
        return ips;
      }
      let extPos: number = extSeq.valueStart;
      while (extPos < extSeq.valueEnd) {
        const ext: DerTlv | null = OpenMeetingHttpClient.readDerTlv(der, extPos, extSeq.valueEnd);
        if (ext === null) {
          break;
        }
        extPos = ext.nextOffset;
        if (ext.tag !== 0x30) {
          continue;
        }
        const oid: DerTlv | null = OpenMeetingHttpClient.readDerTlv(der, ext.valueStart, ext.valueEnd);
        if (
          oid === null ||
          oid.tag !== 0x06 ||
          (oid.valueEnd - oid.valueStart) !== 3 ||
          der[oid.valueStart] !== 0x55 ||
          der[oid.valueStart + 1] !== 0x1d ||
          der[oid.valueStart + 2] !== 0x11
        ) {
          continue;
        }
        let nextTlv: DerTlv | null = OpenMeetingHttpClient.readDerTlv(der, oid.nextOffset, ext.valueEnd);
        if (nextTlv !== null && nextTlv.tag === 0x01) {
          nextTlv = OpenMeetingHttpClient.readDerTlv(der, nextTlv.nextOffset, ext.valueEnd);
        }
        if (nextTlv === null || nextTlv.tag !== 0x04) {
          continue;
        }
        const generalNames: DerTlv | null = OpenMeetingHttpClient.readDerTlv(der, nextTlv.valueStart, nextTlv.valueEnd);
        if (generalNames === null || generalNames.tag !== 0x30) {
          continue;
        }
        let gnPos: number = generalNames.valueStart;
        while (gnPos < generalNames.valueEnd) {
          const gn: DerTlv | null = OpenMeetingHttpClient.readDerTlv(der, gnPos, generalNames.valueEnd);
          if (gn === null) {
            break;
          }
          gnPos = gn.nextOffset;
          const ipLen: number = gn.valueEnd - gn.valueStart;
          if (gn.tag === 0x87 && (ipLen === 4 || ipLen === 16)) {
            ips.push(der.slice(gn.valueStart, gn.valueEnd));
          }
        }
      }
      break;
    }
    return ips;
  }

  private matchesIpBytes(a: Uint8Array, b: Uint8Array): boolean {
    if (a.length !== b.length) {
      return false;
    }
    for (let i: number = 0; i < a.length; i++) {
      if (a[i] !== b[i]) {
        return false;
      }
    }
    return true;
  }

  private createUserCaValidator(): rcp.ValidationCallback {
    return async (ctx: rcp.ValidationContext): Promise<boolean> => {
      if (ctx.pemCerts === undefined || ctx.pemCerts.length === 0) {
        return false;
      }
      try {
        const joinedPem: string = ctx.pemCerts.join('\n');
        const chainBytes: Uint8Array = this.utf8Encoder.encodeInto(joinedPem);
        const chain: cert.X509CertChain = await cert.createX509CertChain({
          data: chainBytes,
          encodingFormat: cert.EncodingFormat.FORMAT_PEM
        });
        const userAnchors: Array<cert.X509TrustAnchor> = await this.loadUserCaAnchors();
        const isIp: boolean = OpenMeetingHttpClient.isIpLiteral(ctx.host);
        const validateParam: cert.CertChainValidationParameters = {
          trustAnchors: userAnchors,
          trustSystemCa: true,
          policy: isIp
            ? cert.ValidationPolicyType.VALIDATION_POLICY_TYPE_X509
            : cert.ValidationPolicyType.VALIDATION_POLICY_TYPE_SSL
        };
        if (!isIp && ctx.host.length > 0) {
          validateParam.sslHostname = ctx.host;
        }
        await chain.validate(validateParam);
        if (isIp && ctx.host.length > 0) {
          const targetIpBytes: Uint8Array | null = OpenMeetingHttpClient.parseIpLiteralBytes(ctx.host);
          const certs: Array<cert.X509Cert> = chain.getCertList();
          if (targetIpBytes === null || certs.length === 0) {
            return false;
          }
          const leafEncoded: cert.EncodingBlob = await certs[0].getEncoded();
          const sanIps: Array<Uint8Array> = OpenMeetingHttpClient.extractDerSanIpBytes(leafEncoded.data);
          let ipMatched: boolean = false;
          for (let i: number = 0; i < sanIps.length; i++) {
            if (this.matchesIpBytes(sanIps[i], targetIpBytes)) {
              ipMatched = true;
              break;
            }
          }
          if (!ipMatched) {
            return false;
          }
        }
        return true;
      } catch (valErr) {
        CohavoraLogger.warn('OpenMeetingHttp', 'validateUserCa', valErr as Object);
        return false;
      }
    };
  }

  private buildRcpSessionConfig(connectMs: number, transferMs: number): rcp.SessionConfiguration {
    const securityCfg: rcp.SecurityConfiguration = {
      tlsRange: { min: 'TlsV1.2', max: 'TlsV1.3' },
      remoteValidation: this.trustUserCa ? this.createUserCaValidator() : 'system'
    };
    const transferCfg: rcp.TransferConfiguration = {
      autoRedirect: false,
      timeout: {
        connectMs: connectMs,
        transferMs: transferMs
      }
    };
    const sessionCfg: rcp.SessionConfiguration = {
      requestConfiguration: {
        transfer: transferCfg,
        proxy: 'no-proxy',
        security: securityCfg
      }
    };
    if (deviceInfo.sdkApiVersion >= 26) {
      sessionCfg.sessionPathPreference = 'mptcp';
    }
    return sessionCfg;
  }

  private ensureRcpSession(): rcp.Session {
    if (this.rcpSession !== null) {
      return this.rcpSession;
    }
    const created: rcp.Session = rcp.createSession(
      this.buildRcpSessionConfig(this.connectTimeoutMs, this.readTimeoutMs)
    );
    this.rcpSession = created;
    return created;
  }

  public configureEndpoint(rawUrl: string, allowCleartext: boolean): ServiceEndpointEvaluation {
    const evalResult: ServiceEndpointEvaluation = ServiceEndpointPolicy.evaluate(rawUrl, allowCleartext);
    this.endpointEval = evalResult;
    const nextBase: string = evalResult.isRequestAllowed() ? evalResult.canonicalUrl : '';
    if (nextBase !== this.baseUrl || allowCleartext !== this.allowCleartext) {
      this.baseUrl = nextBase;
      this.allowCleartext = allowCleartext;
      this.resetRcpSession();
    }
    setActiveMediaServerBaseUrl(this.baseUrl);
    return evalResult;
  }

  public setSession(nextSession: AuthSession | null): number {
    this.authRevision += 1;
    this.rejectedAtRevision = -1;
    this.session = nextSession;
    if (nextSession !== null && nextSession.serverBaseUrl.length > 0) {
      this.configureEndpoint(nextSession.serverBaseUrl, nextSession.allowHttpCleartext);
    } else {
      setActiveMediaServerBaseUrl(this.baseUrl);
    }
    return this.authRevision;
  }

  public updateRefreshedSession(nextSession: AuthSession): void {
    this.session = nextSession;
    this.rejectedAtRevision = -1;
    if (nextSession.serverBaseUrl.length > 0) {
      this.configureEndpoint(nextSession.serverBaseUrl, nextSession.allowHttpCleartext);
    } else {
      setActiveMediaServerBaseUrl(this.baseUrl);
    }
  }

  public currentAuthRevision(): number {
    return this.authRevision;
  }

  public currentBaseUrl(): string {
    return this.baseUrl;
  }

  public currentSession(): AuthSession | null {
    return this.session;
  }

  public async postJson<T>(
    path: string,
    bodyObject: Object,
    parser: (dataRecord: Record<string, Object>) => T | null,
    overrideBaseUrl: string = '',
    creationE2eeRequired?: boolean
  ): Promise<HttpApiResult<T>> {
    const targetEval: ServiceEndpointEvaluation = overrideBaseUrl.trim().length > 0
      ? ServiceEndpointPolicy.evaluate(overrideBaseUrl, this.allowCleartext)
      : this.endpointEval;

    if (!targetEval.isRequestAllowed()) {
      return HttpApiResult.failure<T>(-1, targetEval.getReason(), '');
    }
    if (
      overrideBaseUrl.trim().length > 0 &&
      this.endpointEval.isRequestAllowed() &&
      path !== '/user/login' &&
      !ServiceEndpointPolicy.isSameOrigin(this.endpointEval, targetEval)
    ) {
      return HttpApiResult.failure<T>(-4, 'Origin mismatch rejected by endpoint policy', '');
    }

    const requestRevision: number = this.authRevision;
    const token: string = this.session !== null ? this.session.imToken : '';
    const opId: string = util.generateRandomUUID(true);
    const fullUrl: string = `${targetEval.canonicalUrl}${path}`;
    const bodyText: string = JSON.stringify(bodyObject);

    const maxAttempts: number = AuthRequestPolicy.canRetryIdempotent(path) ? 2 : 1;
    let lastError: HttpApiResult<T> = HttpApiResult.failure<T>(-1, 'Request not executed', opId);

    for (let attempt: number = 0; attempt < maxAttempts; attempt++) {
      if (attempt > 0 && requestRevision !== this.authRevision && path !== '/user/login') {
        return HttpApiResult.failure<T>(-2, 'Superseded by newer auth revision', opId, 0);
      }
      const singleOutcome = await this.executeSinglePost(
        fullUrl,
        path,
        token,
        opId,
        bodyText,
        requestRevision,
        parser,
        creationE2eeRequired
      );
      lastError = singleOutcome.result;
      if (lastError.ok) {
        return lastError;
      }

      const canAttemptRefresh: boolean =
        token.length > 0 &&
        this.onTokenRefreshNeeded !== null &&
        AuthRequestPolicy.canReplayAfterRefresh(path);
      const rejectionV2: CredentialRejectionV2 = AuthRequestPolicy.classifyRejectionV2(
        lastError.httpStatus,
        lastError.errCode,
        lastError.errMsg
      );
      if (canAttemptRefresh && rejectionV2 === CredentialRejectionV2.RECOVERABLE_ACCESS_EXPIRED) {
        const refreshHandler = this.onTokenRefreshNeeded;
        if (refreshHandler !== null) {
          const outcome: TokenRefreshOutcome = await refreshHandler(token);
          if (outcome.status === TokenRefreshStatus.REFRESHED && outcome.newToken.length > 0) {
            if (requestRevision !== this.authRevision) {
              return HttpApiResult.failure<T>(-2, 'Superseded by newer auth revision', opId, 0);
            }
            const replayOutcome = await this.executeSinglePost(
              fullUrl,
              path,
              outcome.newToken,
              opId,
              bodyText,
              requestRevision,
              parser,
              creationE2eeRequired
            );
            if (!replayOutcome.result.ok) {
              this.notifyAuthRejectionIfNeeded(
                requestRevision,
                replayOutcome.result.httpStatus,
                replayOutcome.result.errCode,
                replayOutcome.result.errMsg
              );
            }
            return replayOutcome.result;
          }
          return lastError;
        }
      }

      if (lastError.httpStatus >= 400 || lastError.errCode > 0) {
        this.notifyAuthRejectionIfNeeded(
          requestRevision,
          lastError.httpStatus,
          lastError.errCode,
          lastError.errMsg
        );
      }
      // Only retry transient pre-response transport failures (httpStatus === 0 && errCode === -1).
      if (
        lastError.httpStatus >= 400 ||
        lastError.errCode > 0 ||
        lastError.httpStatus > 0 ||
        !singleOutcome.transientPreResponse
      ) {
        break;
      }
      if (attempt + 1 < maxAttempts) {
        this.evictIdleConnections();
        await OpenMeetingHttpClient.delayMs(120);
      }
    }
    return lastError;
  }

  private createDetachedRcpSession(): rcp.Session {
    return rcp.createSession(this.buildRcpSessionConfig(4000, 5000));
  }

  public unregisterDetachedPushToken(
    serverBaseUrl: string,
    token: string,
    userId: string,
    deviceId: string,
    pushToken: string,
    appId: string
  ): void {
    const cleanUserId: string = userId.trim();
    const cleanDeviceId: string = deviceId.trim();
    const cleanAuthToken: string = token.trim();
    if (cleanUserId.length === 0 || cleanDeviceId.length === 0 || cleanAuthToken.length === 0) {
      return;
    }
    const targetEval: ServiceEndpointEvaluation = ServiceEndpointPolicy.evaluate(
      serverBaseUrl,
      this.allowCleartext
    );
    if (!targetEval.isRequestAllowed()) {
      return;
    }
    const fullUrl: string = `${targetEval.canonicalUrl}${OpenMeetingEndpoints.USER_UNREGISTER_PUSH_TOKEN}`;
    const opId: string = util.generateRandomUUID(true);
    const headers: Record<string, string> = AuthRequestPolicy.buildRequestHeaders(cleanAuthToken, opId);
    const body: Record<string, Object> = {};
    body['userID'] = cleanUserId;
    body['deviceID'] = cleanDeviceId;
    body['platform'] = 'ohos';
    body['provider'] = 'ohos_push';
    body['token'] = pushToken.trim();
    body['appID'] = appId.trim();
    const bodyText: string = JSON.stringify(body);
    this.sendDetachedPostAsync(fullUrl, headers, bodyText).catch((err: Object) => {
      CohavoraLogger.warn('OpenMeetingHttp', 'unregisterPushToken', err);
    });
  }

  private async sendDetachedPostAsync(
    fullUrl: string,
    headers: Record<string, string>,
    bodyText: string
  ): Promise<void> {
    let detachedSession: rcp.Session | null = null;
    try {
      detachedSession = this.createDetachedRcpSession();
      const rcpHeaders: rcp.RequestHeaders = headers;
      const req: rcp.Request = new rcp.Request(fullUrl, 'POST', rcpHeaders, bodyText);
      await detachedSession.fetch(req);
    } catch (err) {
      CohavoraLogger.warn('OpenMeetingHttp', 'sendDetachedPost', err as Object);
    } finally {
      if (detachedSession !== null) {
        try {
          detachedSession.close();
        } catch (closeErr) {
          CohavoraLogger.warn('OpenMeetingHttp', 'closeDetachedSession', closeErr as Object);
        }
      }
    }
  }

  private decodeResponseBody(resp: rcp.Response): string {
    const asText: string | null = resp.toString();
    if (asText !== null) {
      return asText;
    }
    if (resp.body !== undefined && resp.body.byteLength > 0) {
      return this.utf8Decoder.decodeToString(new Uint8Array(resp.body));
    }
    return '';
  }

  private async executeSinglePost<T>(
    fullUrl: string,
    path: string,
    token: string,
    opId: string,
    bodyText: string,
    requestRevision: number,
    parser: (dataRecord: Record<string, Object>) => T | null,
    creationE2eeRequired?: boolean
  ): Promise<SinglePostOutcome<T>> {
    const headers: Record<string, string> = AuthRequestPolicy.buildRequestHeaders(token, opId);

    if (creationE2eeRequired !== undefined) {
      headers['X-Meeting-E2EE-Required'] = String(creationE2eeRequired);
    }

    const rcpHeaders: rcp.RequestHeaders = headers;
    const req: rcp.Request = new rcp.Request(fullUrl, 'POST', rcpHeaders, bodyText);

    try {
      const resp: rcp.Response = await this.ensureRcpSession().fetch(req);
      if (requestRevision !== this.authRevision && path !== '/user/login') {
        return {
          result: HttpApiResult.failure<T>(-2, 'Superseded by newer auth revision', opId, resp.statusCode),
          transientPreResponse: false
        };
      }

      if (resp.statusCode >= 300 && resp.statusCode < 400) {
        return {
          result: HttpApiResult.failure<T>(
            resp.statusCode,
            OpenMeetingHttpClient.formatHttpError(1, resp.statusCode, 0, 'redirect blocked'),
            opId,
            resp.statusCode
          ),
          transientPreResponse: false
        };
      }

      const rawText: string = this.decodeResponseBody(resp);
      if (rawText.length > OpenMeetingHttpClient.MAX_RESPONSE_BODY_BYTES) {
        return {
          result: HttpApiResult.failure<T>(
            resp.statusCode,
            'Response body exceeded 4MB limit',
            opId,
            resp.statusCode
          ),
          transientPreResponse: false
        };
      }
      const parsed: Record<string, Object> | null = JsonFieldReader.parseRecord(rawText);
      if (parsed === null) {
        const msg: string = OpenMeetingHttpClient.formatHttpError(
          5,
          resp.statusCode,
          0,
          SafeLogRedactor.redactText(rawText)
        );
        return {
          result: HttpApiResult.failure<T>(resp.statusCode, msg, opId, resp.statusCode),
          transientPreResponse: false
        };
      }

      const errCode: number = JsonFieldReader.num(parsed, 'errCode', 0);
      const errMsg: string = JsonFieldReader.str(parsed, 'errMsg', JsonFieldReader.str(parsed, 'errDlt'));

      if (errCode !== 0 || resp.statusCode >= 400) {
        const layer: number = errCode !== 0 ? 4 : 2;
        return {
          result: HttpApiResult.failure<T>(
            errCode !== 0 ? errCode : resp.statusCode,
            OpenMeetingHttpClient.formatHttpError(layer, resp.statusCode, errCode, errMsg),
            opId,
            resp.statusCode
          ),
          transientPreResponse: false
        };
      }

      const dataObj: Record<string, Object> = JsonFieldReader.obj(parsed, 'data') ?? parsed;
      const mapped: T | null = parser(dataObj);
      if (mapped === null) {
        return {
          result: HttpApiResult.failure<T>(-3, 'Malformed response payload', opId, resp.statusCode),
          transientPreResponse: false
        };
      }
      return {
        result: HttpApiResult.success<T>(mapped, opId, resp.statusCode),
        transientPreResponse: false
      };
    } catch (err) {
      const bErr = err as BusinessError;
      const errNumber: number = typeof bErr.code === 'number' ? bErr.code : 0;
      if (errNumber === RCP_ERR_SESSION_CLOSED) {
        this.resetRcpSession();
      }
      const errMessage: string = SafeLogRedactor.redactText(
        err instanceof Error ? err.message : String(err)
      );
      return {
        result: HttpApiResult.failure<T>(
          -1,
          OpenMeetingHttpClient.formatHttpError(3, 0, 0, errMessage),
          opId,
          0
        ),
        transientPreResponse: !OpenMeetingHttpClient.isNonTransientRcpCode(errNumber)
      };
    }
  }

  private static formatHttpError(
    layer: number,
    statusCode: number,
    errCode: number,
    rawMessage: string
  ): string {
    const key: number = BusinessNativeBridge.omClassifyError(
      layer,
      errCode,
      errCode,
      rawMessage,
      false
    );
    return OpenMeetingErrorFormatter.formatByErrorKey(key, statusCode, errCode, rawMessage);
  }

  public async streamSse(
    path: string,
    bodyObject: Object,
    onChunk: (textChunk: string) => void,
    overrideBaseUrl: string = ''
  ): Promise<HttpApiResult<boolean>> {
    const targetEval: ServiceEndpointEvaluation = overrideBaseUrl.trim().length > 0
      ? ServiceEndpointPolicy.evaluate(overrideBaseUrl, this.allowCleartext)
      : this.endpointEval;
    if (!targetEval.isRequestAllowed()) {
      return HttpApiResult.failure<boolean>(-1, targetEval.getReason(), '');
    }
    if (
      overrideBaseUrl.trim().length > 0 &&
      this.endpointEval.isRequestAllowed() &&
      !ServiceEndpointPolicy.isSameOrigin(this.endpointEval, targetEval)
    ) {
      return HttpApiResult.failure<boolean>(-4, 'Origin mismatch rejected by endpoint policy', '');
    }
    const initialToken: string = this.session !== null ? this.session.imToken : '';
    const requestRevision: number = this.authRevision;
    const opId: string = util.generateRandomUUID(true);
    const fullUrl: string = `${targetEval.canonicalUrl}${path}`;
    const bodyText: string = JSON.stringify(bodyObject);

    const runSseOnce = async (bearerToken: string): Promise<HttpApiResult<boolean>> => {
      const headers: Record<string, string> = AuthRequestPolicy.buildRequestHeaders(bearerToken, opId);
      headers['Accept'] = 'text/event-stream';
      const rcpHeaders: rcp.RequestHeaders = headers;
      const req: rcp.Request = new rcp.Request(fullUrl, 'POST', rcpHeaders, bodyText);
      const streamDecoder: util.TextDecoder = util.TextDecoder.create('utf-8', { ignoreBOM: true });
      const incomingCallback: rcp.IncomingDataCallback = (incomingData: ArrayBuffer): void => {
        if (incomingData.byteLength > 0) {
          const chunkText: string = streamDecoder.decodeToString(
            new Uint8Array(incomingData),
            { stream: true }
          );
          if (chunkText.length > 0) {
            onChunk(chunkText);
          }
        }
      };
      req.destination = incomingCallback;

      try {
        const resp: rcp.Response = await this.ensureRcpSession().fetch(req);
        if (resp.statusCode >= 300 && resp.statusCode < 400) {
          return HttpApiResult.failure<boolean>(resp.statusCode, 'redirect blocked', opId, resp.statusCode);
        }
        if (resp.statusCode >= 400) {
          return HttpApiResult.failure<boolean>(resp.statusCode, `HTTP ${resp.statusCode}`, opId, resp.statusCode);
        }
        return HttpApiResult.success<boolean>(true, opId, resp.statusCode);
      } catch (err) {
        const errMessage: string = SafeLogRedactor.redactText(
          err instanceof Error ? err.message : String(err)
        );
        return HttpApiResult.failure<boolean>(-1, errMessage, opId, 0);
      }
    };

    const firstRes: HttpApiResult<boolean> = await runSseOnce(initialToken);
    if (firstRes.ok) {
      return firstRes;
    }
    if (
      initialToken.length > 0 &&
      this.onTokenRefreshNeeded !== null &&
      AuthRequestPolicy.canReplayAfterRefresh(path)
    ) {
      const rejV2: CredentialRejectionV2 = AuthRequestPolicy.classifyRejectionV2(
        firstRes.httpStatus,
        firstRes.errCode,
        firstRes.errMsg
      );
      if (rejV2 === CredentialRejectionV2.RECOVERABLE_ACCESS_EXPIRED) {
        const refreshHandler = this.onTokenRefreshNeeded;
        if (refreshHandler !== null) {
          const refreshOutcome: TokenRefreshOutcome = await refreshHandler(initialToken);
          if (
            refreshOutcome.status === TokenRefreshStatus.REFRESHED &&
            refreshOutcome.newToken.length > 0 &&
            requestRevision === this.authRevision
          ) {
            const replayRes: HttpApiResult<boolean> = await runSseOnce(refreshOutcome.newToken);
            if (!replayRes.ok) {
              this.notifyAuthRejectionIfNeeded(
                requestRevision,
                replayRes.httpStatus,
                replayRes.errCode,
                replayRes.errMsg
              );
            }
            return replayRes;
          }
          return firstRes;
        }
      }
    }
    if (firstRes.httpStatus >= 400) {
      this.notifyAuthRejectionIfNeeded(requestRevision, firstRes.httpStatus, firstRes.errCode, firstRes.errMsg);
    }
    return firstRes;
  }

  public async refreshToken(
    refreshToken: string,
    deviceId: string,
    platform: string = 'harmonyos'
  ): Promise<HttpApiResult<RefreshTokenResult>> {
    const body: Record<string, Object> = {};
    body['refreshToken'] = refreshToken;
    body['deviceID'] = deviceId;
    body['platform'] = platform;
    return this.postJson<RefreshTokenResult>(
      OpenMeetingEndpoints.USER_REFRESH_TOKEN,
      body,
      (data: Record<string, Object>): RefreshTokenResult | null =>
        OpenMeetingJsonParsers.parseRefreshTokenResult(data)
    );
  }

  public async listUserSessions(): Promise<HttpApiResult<Array<ActiveSessionInfo>>> {
    const body: Record<string, Object> = {};
    return this.postJson<Array<ActiveSessionInfo>>(
      OpenMeetingEndpoints.USER_SESSIONS,
      body,
      (data: Record<string, Object>): Array<ActiveSessionInfo> =>
        OpenMeetingJsonParsers.parseActiveSessionArray(JsonFieldReader.arr(data, 'sessions'))
    );
  }

  public async revokeSession(sessionId: string): Promise<HttpApiResult<boolean>> {
    const body: Record<string, Object> = {};
    body['sessionID'] = sessionId;
    return this.postJson<boolean>(
      OpenMeetingEndpoints.USER_REVOKE_SESSION,
      body,
      (data: Record<string, Object>): boolean => JsonFieldReader.bool(data, 'revoked', true)
    );
  }

  public async requestRoomCaptionAgent(
    meetingId: string,
    forceTakeover: boolean,
    targetLanguage: string = ''
  ): Promise<HttpApiResult<AgentTokenResult>> {
    const session: AuthSession | null = this.session;
    if (session === null || session.imToken.length === 0) {
      return HttpApiResult.failure<AgentTokenResult>(-1, 'Unauthenticated session', '');
    }
    const cleanTarget: string = targetLanguage.trim();
    const translating: boolean = cleanTarget.length > 0;
    const body: Record<string, Object> = {};
    body['meetingID'] = meetingId;
    body['userID'] = session.userId;
    body['role'] = translating ? 'translator' : 'transcriber';
    body['displayName'] = translating ? 'Cohavora Translator' : 'Cohavora Transcriber';
    body['forceTakeover'] = forceTakeover;
    if (translating) {
      body['sourceLanguage'] = 'auto';
      body['targetLanguage'] = cleanTarget;
    }
    return this.postJson<AgentTokenResult>(
      OpenMeetingEndpoints.REQUEST_AGENT_TOKEN,
      body,
      (data: Record<string, Object>): AgentTokenResult =>
        OpenMeetingJsonParsers.parseAgentToken(data, meetingId)
    );
  }

  public async getAgentStatus(meetingId: string): Promise<HttpApiResult<AgentStatusResult>> {
    const session: AuthSession | null = this.session;
    if (session === null || session.imToken.length === 0) {
      return HttpApiResult.failure<AgentStatusResult>(-1, 'Unauthenticated session', '');
    }
    const body: Record<string, Object> = {};
    body['meetingID'] = meetingId;
    body['userID'] = session.userId;
    return this.postJson<AgentStatusResult>(
      OpenMeetingEndpoints.GET_AGENT_STATUS,
      body,
      (data: Record<string, Object>): AgentStatusResult =>
        OpenMeetingJsonParsers.parseAgentStatus(data, meetingId)
    );
  }

  public async advanceInviteKey(
    callId: string,
    step: string,
    message: string = '',
    proof: string = ''
  ): Promise<HttpApiResult<InviteKeySignal>> {
    const body: Record<string, Object> = {};
    body['callID'] = callId;
    body['keyStep'] = step;
    if (message.length > 0) {
      body['keyMessage'] = message;
    }
    if (proof.length > 0) {
      body['keyProof'] = proof;
    }
    return this.postJson<InviteKeySignal>(
      OpenMeetingEndpoints.CALL_ACCEPT,
      body,
      (data: Record<string, Object>): InviteKeySignal | null => {
        const keyState: Record<string, Object> | null = JsonFieldReader.obj(data, 'keyState');
        if (keyState === null) {
          return null;
        }
        return {
          step: JsonFieldReader.str(keyState, 'step'),
          message: JsonFieldReader.str(keyState, 'message'),
          proof: JsonFieldReader.str(keyState, 'proof')
        };
      }
    );
  }

  public async listJoinedGuilds(): Promise<HttpApiResult<Array<GuildSnapshot>>> {
    const body: Record<string, Object> = {};
    return this.postJson<Array<GuildSnapshot>>(
      OpenMeetingEndpoints.GUILD_LIST_JOINED,
      body,
      (data: Record<string, Object>): Array<GuildSnapshot> => OpenMeetingJsonParsers.parseGuildSnapshots(data)
    );
  }

  public async createGuild(
    name: string,
    templateKey: string,
    iconText: string = '',
    iconColor: string = '',
    regionTag: string = '',
    inviteOnly?: boolean,
    iconUrl: string = ''
  ): Promise<HttpApiResult<GuildSnapshot>> {
    const body: Record<string, Object> = {};
    body['name'] = name.trim();
    body['templateKey'] = templateKey.trim();
    if (iconText.trim().length > 0) {
      body['iconText'] = iconText.trim();
    }
    if (iconColor.trim().length > 0) {
      body['iconColor'] = iconColor.trim();
    }
    if (iconUrl.trim().length > 0) {
      body['iconUrl'] = iconUrl.trim();
    }
    if (regionTag.trim().length > 0) {
      body['regionTag'] = regionTag.trim();
    }
    if (inviteOnly !== undefined) {
      body['inviteOnly'] = inviteOnly;
    }
    return this.postJson<GuildSnapshot>(
      OpenMeetingEndpoints.GUILD_CREATE,
      body,
      (data: Record<string, Object>): GuildSnapshot | null => OpenMeetingJsonParsers.parseGuildSnapshot(data)
    );
  }

  public async joinGuildByInvite(codeOrGuildId: string): Promise<HttpApiResult<GuildSnapshot>> {
    const body: Record<string, Object> = {};
    body['codeOrGuildId'] = codeOrGuildId.trim();
    return this.postJson<GuildSnapshot>(
      OpenMeetingEndpoints.GUILD_JOIN_BY_INVITE,
      body,
      (data: Record<string, Object>): GuildSnapshot | null => OpenMeetingJsonParsers.parseGuildSnapshot(data)
    );
  }

  public async leaveGuild(guildId: string): Promise<HttpApiResult<string>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    return this.postJson<string>(
      OpenMeetingEndpoints.GUILD_LEAVE,
      body,
      (data: Record<string, Object>): string => JsonFieldReader.str(data, 'guildId', guildId.trim())
    );
  }

  public async updateGuild(patch: UpdateGuildPatch): Promise<HttpApiResult<GuildSnapshot>> {
    const body: Record<string, Object> = {};
    body['guildId'] = patch.guildId.trim();
    if (patch.name !== undefined) {
      body['name'] = patch.name.trim();
    }
    if (patch.iconText !== undefined) {
      body['iconText'] = patch.iconText.trim();
    }
    if (patch.iconColor !== undefined) {
      body['iconColor'] = patch.iconColor.trim();
    }
    if (patch.iconUrl !== undefined) {
      body['iconUrl'] = patch.iconUrl.trim();
    }
    if (patch.description !== undefined) {
      body['description'] = patch.description.trim();
    }
    if (patch.regionTag !== undefined) {
      body['regionTag'] = patch.regionTag.trim();
    }
    if (patch.inviteOnly !== undefined) {
      body['inviteOnly'] = patch.inviteOnly;
    }
    return this.postJson<GuildSnapshot>(
      OpenMeetingEndpoints.GUILD_UPDATE,
      body,
      (data: Record<string, Object>): GuildSnapshot | null => OpenMeetingJsonParsers.parseGuildSnapshot(data)
    );
  }

  public async deleteGuild(guildId: string): Promise<HttpApiResult<string>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    return this.postJson<string>(
      OpenMeetingEndpoints.GUILD_DELETE,
      body,
      (data: Record<string, Object>): string => JsonFieldReader.str(data, 'guildId', guildId.trim())
    );
  }

  public async kickGuildMember(guildId: string, targetUserId: string): Promise<HttpApiResult<boolean>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['targetUserId'] = targetUserId.trim();
    return this.postJson<boolean>(
      OpenMeetingEndpoints.GUILD_KICK_MEMBER,
      body,
      (_data: Record<string, Object>): boolean => true
    );
  }

  public async upsertGuildRole(input: UpsertGuildRoleInput): Promise<HttpApiResult<UpsertGuildRoleResult>> {
    const body: Record<string, Object> = {};
    body['guildId'] = input.guildId.trim();
    if (input.roleId !== undefined && input.roleId.trim().length > 0) {
      body['roleId'] = input.roleId.trim();
    }
    body['name'] = input.name.trim();
    if (input.description !== undefined) {
      body['description'] = input.description.trim();
    }
    if (input.colorHex !== undefined && input.colorHex.trim().length > 0) {
      body['colorHex'] = input.colorHex.trim();
    }
    body['permissions'] = Math.trunc(input.permissions);
    if (input.hoist !== undefined) {
      body['hoist'] = input.hoist;
    }
    if (input.mentionable !== undefined) {
      body['mentionable'] = input.mentionable;
    }
    return this.postJson<UpsertGuildRoleResult>(
      OpenMeetingEndpoints.GUILD_UPSERT_ROLE,
      body,
      (data: Record<string, Object>): UpsertGuildRoleResult | null =>
        OpenMeetingJsonParsers.parseUpsertGuildRoleResult(data)
    );
  }

  public async deleteGuildRole(
    guildId: string,
    roleId: string
  ): Promise<HttpApiResult<DeleteGuildRoleResult>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['roleId'] = roleId.trim();
    return this.postJson<DeleteGuildRoleResult>(
      OpenMeetingEndpoints.GUILD_DELETE_ROLE,
      body,
      (data: Record<string, Object>): DeleteGuildRoleResult =>
        OpenMeetingJsonParsers.parseDeleteGuildRoleResult(data)
    );
  }

  public async listGuildBans(
    guildId: string,
    keyword: string = ''
  ): Promise<HttpApiResult<Array<GuildBan>>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    if (keyword.trim().length > 0) {
      body['keyword'] = keyword.trim();
    }
    return this.postJson<Array<GuildBan>>(
      OpenMeetingEndpoints.GUILD_LIST_BANS,
      body,
      (data: Record<string, Object>): Array<GuildBan> => OpenMeetingJsonParsers.parseGuildBanList(data)
    );
  }

  public async banGuildMember(
    guildId: string,
    targetUserId: string,
    reason: string = ''
  ): Promise<HttpApiResult<GuildBan>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['targetUserId'] = targetUserId.trim();
    if (reason.trim().length > 0) {
      body['reason'] = reason.trim();
    }
    return this.postJson<GuildBan>(
      OpenMeetingEndpoints.GUILD_BAN_MEMBER,
      body,
      (data: Record<string, Object>): GuildBan | null => OpenMeetingJsonParsers.parseGuildBan(data)
    );
  }

  public async unbanGuildMember(guildId: string, targetUserId: string): Promise<HttpApiResult<boolean>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['targetUserId'] = targetUserId.trim();
    return this.postJson<boolean>(
      OpenMeetingEndpoints.GUILD_UNBAN_MEMBER,
      body,
      (_data: Record<string, Object>): boolean => true
    );
  }

  public async uploadMedia(
    dataBase64: string,
    mimeType: string,
    width: number = 0,
    height: number = 0
  ): Promise<HttpApiResult<UploadedMediaInfo>> {
    const body: Record<string, Object> = {};
    body['dataBase64'] = dataBase64;
    body['mimeType'] = mimeType.trim();
    if (width > 0) {
      body['width'] = Math.trunc(width);
    }
    if (height > 0) {
      body['height'] = Math.trunc(height);
    }
    return this.postJson<UploadedMediaInfo>(
      OpenMeetingEndpoints.MEDIA_UPLOAD,
      body,
      (data: Record<string, Object>): UploadedMediaInfo | null =>
        OpenMeetingJsonParsers.parseUploadedMedia(data)
    );
  }

  public async createGuildInvite(
    guildId: string,
    channelId: string = ''
  ): Promise<HttpApiResult<CreateGuildInviteResult>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    if (channelId.trim().length > 0) {
      body['channelId'] = channelId.trim();
    }
    return this.postJson<CreateGuildInviteResult>(
      OpenMeetingEndpoints.GUILD_CREATE_INVITE,
      body,
      (data: Record<string, Object>): CreateGuildInviteResult | null =>
        OpenMeetingJsonParsers.parseCreateGuildInviteResult(data)
    );
  }

  public async listGuildMembers(guildId: string): Promise<HttpApiResult<Array<GuildMember>>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    return this.postJson<Array<GuildMember>>(
      OpenMeetingEndpoints.GUILD_LIST_MEMBERS,
      body,
      (data: Record<string, Object>): Array<GuildMember> => OpenMeetingJsonParsers.parseGuildMembers(data)
    );
  }

  public async updateGuildMemberRoles(
    guildId: string,
    targetUserId: string,
    roleIds: Array<string>
  ): Promise<HttpApiResult<Array<string>>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['targetUserId'] = targetUserId.trim();
    body['roleIds'] = roleIds;
    return this.postJson<Array<string>>(
      OpenMeetingEndpoints.GUILD_UPDATE_MEMBER_ROLES,
      body,
      (data: Record<string, Object>): Array<string> => JsonFieldReader.strList(data, 'roleIds')
    );
  }

  public async kickVoiceMember(
    guildId: string,
    channelId: string,
    targetUserId: string
  ): Promise<HttpApiResult<boolean>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['channelId'] = channelId.trim();
    body['targetUserId'] = targetUserId.trim();
    return this.postJson<boolean>(
      OpenMeetingEndpoints.GUILD_KICK_VOICE_MEMBER,
      body,
      (_data: Record<string, Object>): boolean => true
    );
  }

  public async createGuildChannel(
    guildId: string,
    kind: string,
    name: string,
    topic: string = '',
    parentId: string = '',
    userLimit: number = 0,
    bitrateKbps: number = 64,
    password: string = '',
    exposeVoicePresence?: boolean
  ): Promise<HttpApiResult<GuildChannel>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['kind'] = kind.trim();
    body['name'] = name.trim();
    body['topic'] = topic.trim();
    if (parentId.trim().length > 0) {
      body['parentId'] = parentId.trim();
    }
    body['userLimit'] = Math.max(0, Math.trunc(userLimit));
    body['bitrateKbps'] = Math.max(0, Math.trunc(bitrateKbps));
    if (password.trim().length > 0) {
      body['password'] = password.trim();
    }
    if (exposeVoicePresence !== undefined) {
      body['exposeVoicePresence'] = exposeVoicePresence;
    }
    return this.postJson<GuildChannel>(
      OpenMeetingEndpoints.GUILD_CREATE_CHANNEL,
      body,
      (data: Record<string, Object>): GuildChannel | null => {
        const chObj: Record<string, Object> = JsonFieldReader.obj(data, 'channel') ?? data;
        const parsed: GuildChannel = OpenMeetingJsonParsers.parseGuildChannel(chObj);
        return parsed.channelId.length > 0 ? parsed : null;
      }
    );
  }

  public async updateGuildChannel(
    guildId: string,
    channelId: string,
    name?: string,
    topic?: string,
    userLimit?: number,
    bitrateKbps?: number,
    position?: number,
    password?: string,
    exposeVoicePresence?: boolean
  ): Promise<HttpApiResult<GuildChannel>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['channelId'] = channelId.trim();
    if (name !== undefined) {
      body['name'] = name.trim();
    }
    if (topic !== undefined) {
      body['topic'] = topic.trim();
    }
    if (userLimit !== undefined) {
      body['userLimit'] = Math.max(0, Math.trunc(userLimit));
    }
    if (bitrateKbps !== undefined) {
      body['bitrateKbps'] = Math.max(0, Math.trunc(bitrateKbps));
    }
    if (position !== undefined) {
      body['position'] = Math.trunc(position);
    }
    if (password !== undefined) {
      body['password'] = password.trim();
    }
    if (exposeVoicePresence !== undefined) {
      body['exposeVoicePresence'] = exposeVoicePresence;
    }
    return this.postJson<GuildChannel>(
      OpenMeetingEndpoints.GUILD_UPDATE_CHANNEL,
      body,
      (data: Record<string, Object>): GuildChannel | null => {
        const chObj: Record<string, Object> = JsonFieldReader.obj(data, 'channel') ?? data;
        const parsed: GuildChannel = OpenMeetingJsonParsers.parseGuildChannel(chObj);
        return parsed.channelId.length > 0 ? parsed : null;
      }
    );
  }

  public async deleteGuildChannel(guildId: string, channelId: string): Promise<HttpApiResult<boolean>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['channelId'] = channelId.trim();
    return this.postJson<boolean>(
      OpenMeetingEndpoints.GUILD_DELETE_CHANNEL,
      body,
      (_data: Record<string, Object>): boolean => true
    );
  }

  public async setGuildPref(patch: SetGuildPrefPatch): Promise<HttpApiResult<SetGuildPrefResult>> {
    const body: Record<string, Object> = {};
    body['guildId'] = patch.guildId.trim();
    if (patch.channelId !== undefined && patch.channelId.trim().length > 0) {
      body['channelId'] = patch.channelId.trim();
    }
    if (patch.muteDurationMinutes !== undefined) {
      body['muteDurationMinutes'] = Math.trunc(patch.muteDurationMinutes);
    }
    if (patch.followed !== undefined) {
      body['followed'] = patch.followed;
    }
    if (patch.collapsed !== undefined) {
      body['collapsed'] = patch.collapsed;
    }
    if (patch.markReadSeq !== undefined) {
      body['markReadSeq'] = Math.trunc(patch.markReadSeq);
    }
    if (patch.allowDirectMessages !== undefined) {
      body['allowDirectMessages'] = patch.allowDirectMessages;
    }
    if (patch.suppressEveryone !== undefined) {
      body['suppressEveryone'] = patch.suppressEveryone;
    }
    return this.postJson<SetGuildPrefResult>(
      OpenMeetingEndpoints.GUILD_SET_PREF,
      body,
      (data: Record<string, Object>): SetGuildPrefResult => OpenMeetingJsonParsers.parseSetGuildPrefResult(data)
    );
  }

  public async joinGuildVoice(
    guildId: string,
    channelId: string,
    selfMuted: boolean,
    selfDeafened: boolean,
    password: string = ''
  ): Promise<HttpApiResult<JoinVoiceCredentials>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['channelId'] = channelId.trim();
    body['selfMuted'] = selfMuted;
    body['selfDeafened'] = selfDeafened;
    if (password.trim().length > 0) {
      body['password'] = password.trim();
    }
    return this.postJson<JoinVoiceCredentials>(
      OpenMeetingEndpoints.GUILD_JOIN_VOICE,
      body,
      (data: Record<string, Object>): JoinVoiceCredentials | null =>
        OpenMeetingJsonParsers.parseJoinVoiceCredentials(data)
    );
  }

  public async updateGuildVoiceState(
    guildId: string,
    channelId: string,
    selfMuted: boolean,
    selfDeafened: boolean,
    screenSharing: boolean,
    shareTitle: string = '',
    cameraOn: boolean = false
  ): Promise<HttpApiResult<VoiceMemberState>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['channelId'] = channelId.trim();
    body['selfMuted'] = selfMuted;
    body['selfDeafened'] = selfDeafened;
    body['screenSharing'] = screenSharing;
    body['shareTitle'] = shareTitle.trim();
    body['cameraOn'] = cameraOn;
    return this.postJson<VoiceMemberState>(
      OpenMeetingEndpoints.GUILD_UPDATE_VOICE_STATE,
      body,
      (data: Record<string, Object>): VoiceMemberState => {
        const vsObj: Record<string, Object> = JsonFieldReader.obj(data, 'voiceState') ?? data;
        return OpenMeetingJsonParsers.parseVoiceMemberState(vsObj);
      }
    );
  }

  public async leaveGuildVoice(guildId: string, channelId: string = ''): Promise<HttpApiResult<boolean>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    if (channelId.trim().length > 0) {
      body['channelId'] = channelId.trim();
    }
    return this.postJson<boolean>(
      OpenMeetingEndpoints.GUILD_LEAVE_VOICE,
      body,
      (_data: Record<string, Object>): boolean => true
    );
  }

  public async listChannelMessages(
    guildId: string,
    channelId: string,
    beforeSeq: number = 0,
    limit: number = 50,
    pinnedOnly: boolean = false,
    password: string = ''
  ): Promise<HttpApiResult<ChannelMessagePage>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['channelId'] = channelId.trim();
    body['beforeSeq'] = Math.max(0, Math.trunc(beforeSeq));
    body['limit'] = Math.max(1, Math.trunc(limit));
    body['pinnedOnly'] = pinnedOnly;
    if (password.trim().length > 0) {
      body['password'] = password.trim();
    }
    return this.postJson<ChannelMessagePage>(
      OpenMeetingEndpoints.CHANNEL_MSG_HISTORY,
      body,
      (data: Record<string, Object>): ChannelMessagePage => OpenMeetingJsonParsers.parseChannelMessagePage(data)
    );
  }

  public async getChannelMessageHistory(
    guildId: string,
    channelId: string,
    beforeSeq: number = 0,
    limit: number = 50,
    pinnedOnly: boolean = false,
    password: string = ''
  ): Promise<HttpApiResult<ChannelMessagePage>> {
    return this.listChannelMessages(guildId, channelId, beforeSeq, limit, pinnedOnly, password);
  }

  public async sendChannelMessage(
    guildId: string,
    channelId: string,
    content: string,
    kind: string = 'text',
    replyToId: string = '',
    inviteChannelId: string = '',
    mentions: Array<string> = [],
    password: string = '',
    imageUrl: string = '',
    imageWidth: number = 0,
    imageHeight: number = 0
  ): Promise<HttpApiResult<ChannelMessage>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['channelId'] = channelId.trim();
    body['clientMsgId'] = util.generateRandomUUID(true);
    body['kind'] = kind;
    body['content'] = content;
    if (imageUrl.trim().length > 0) {
      body['imageUrl'] = imageUrl.trim();
    }
    if (imageWidth > 0) {
      body['imageWidth'] = Math.trunc(imageWidth);
    }
    if (imageHeight > 0) {
      body['imageHeight'] = Math.trunc(imageHeight);
    }
    if (inviteChannelId.trim().length > 0) {
      body['inviteChannelId'] = inviteChannelId.trim();
    }
    if (replyToId.trim().length > 0) {
      body['replyToId'] = replyToId.trim();
    }
    if (mentions.length > 0) {
      body['mentions'] = mentions;
    }
    if (password.trim().length > 0) {
      body['password'] = password.trim();
    }
    return this.postJson<ChannelMessage>(
      OpenMeetingEndpoints.CHANNEL_MSG_SEND,
      body,
      (data: Record<string, Object>): ChannelMessage | null => OpenMeetingJsonParsers.parseChannelMessage(data)
    );
  }

  public async reactChannelMessage(
    guildId: string,
    channelId: string,
    messageId: string,
    emoji: string,
    add: boolean,
    password: string = ''
  ): Promise<HttpApiResult<ChannelMessage>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['channelId'] = channelId.trim();
    body['messageId'] = messageId.trim();
    body['emoji'] = emoji;
    body['add'] = add;
    if (password.trim().length > 0) {
      body['password'] = password.trim();
    }
    return this.postJson<ChannelMessage>(
      OpenMeetingEndpoints.CHANNEL_MSG_REACT,
      body,
      (data: Record<string, Object>): ChannelMessage | null => OpenMeetingJsonParsers.parseChannelMessage(data)
    );
  }

  public async pinChannelMessage(
    guildId: string,
    channelId: string,
    messageId: string,
    pinned: boolean
  ): Promise<HttpApiResult<ChannelMessage>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['channelId'] = channelId.trim();
    body['messageId'] = messageId.trim();
    body['pinned'] = pinned;
    return this.postJson<ChannelMessage>(
      OpenMeetingEndpoints.CHANNEL_MSG_PIN,
      body,
      (data: Record<string, Object>): ChannelMessage | null => OpenMeetingJsonParsers.parseChannelMessage(data)
    );
  }

  public async deleteChannelMessage(
    guildId: string,
    channelId: string,
    messageId: string
  ): Promise<HttpApiResult<boolean>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    body['channelId'] = channelId.trim();
    body['messageId'] = messageId.trim();
    return this.postJson<boolean>(
      OpenMeetingEndpoints.CHANNEL_MSG_DELETE,
      body,
      (_data: Record<string, Object>): boolean => true
    );
  }

  public async searchChannelMessages(
    guildId: string,
    channelId: string,
    keyword: string,
    limit: number = 40,
    password: string = ''
  ): Promise<HttpApiResult<Array<ChannelMessage>>> {
    const body: Record<string, Object> = {};
    body['guildId'] = guildId.trim();
    if (channelId.trim().length > 0) {
      body['channelId'] = channelId.trim();
    }
    body['keyword'] = keyword.trim();
    body['limit'] = Math.max(1, Math.trunc(limit));
    if (password.trim().length > 0) {
      body['password'] = password.trim();
    }
    return this.postJson<Array<ChannelMessage>>(
      OpenMeetingEndpoints.CHANNEL_MSG_SEARCH,
      body,
      (data: Record<string, Object>): Array<ChannelMessage> => OpenMeetingJsonParsers.parseChannelMessages(data)
    );
  }

  public async listDmThreads(): Promise<HttpApiResult<Array<DmThread>>> {
    const body: Record<string, Object> = {};
    return this.postJson<Array<DmThread>>(
      OpenMeetingEndpoints.DM_LIST_THREADS,
      body,
      (data: Record<string, Object>): Array<DmThread> => OpenMeetingJsonParsers.parseDmThreads(data)
    );
  }

  public async openDmThread(
    peerUserId: string,
    markReadSeq?: number,
    closed: boolean = false
  ): Promise<HttpApiResult<DmThread>> {
    const body: Record<string, Object> = {};
    body['peerUserId'] = peerUserId.trim();
    if (markReadSeq !== undefined) {
      body['markReadSeq'] = Math.trunc(markReadSeq);
    }
    if (closed) {
      body['closed'] = true;
    }
    return this.postJson<DmThread>(
      OpenMeetingEndpoints.DM_OPEN_THREAD,
      body,
      (data: Record<string, Object>): DmThread | null => OpenMeetingJsonParsers.parseDmThread(data)
    );
  }

  public async listDmHistory(
    threadId: string,
    beforeSeq: number = 0,
    limit: number = 50
  ): Promise<HttpApiResult<DmMessagePage>> {
    const body: Record<string, Object> = {};
    body['threadId'] = threadId.trim();
    body['beforeSeq'] = Math.max(0, Math.trunc(beforeSeq));
    body['limit'] = Math.max(1, Math.trunc(limit));
    return this.postJson<DmMessagePage>(
      OpenMeetingEndpoints.DM_HISTORY,
      body,
      (data: Record<string, Object>): DmMessagePage => OpenMeetingJsonParsers.parseDmMessagePage(data)
    );
  }

  public async sendDmMessage(
    threadId: string,
    peerUserId: string,
    content: string,
    kind: string = 'text',
    replyToId: string = '',
    inviteGuildId: string = '',
    inviteChannelId: string = '',
    inviteChannelName: string = ''
  ): Promise<HttpApiResult<DmSendResult>> {
    const body: Record<string, Object> = {};
    if (threadId.trim().length > 0) {
      body['threadId'] = threadId.trim();
    }
    if (peerUserId.trim().length > 0) {
      body['peerUserId'] = peerUserId.trim();
    }
    body['clientMsgId'] = util.generateRandomUUID(true);
    body['kind'] = kind;
    body['content'] = content;
    if (replyToId.trim().length > 0) {
      body['replyToId'] = replyToId.trim();
    }
    if (inviteGuildId.trim().length > 0) {
      body['inviteGuildId'] = inviteGuildId.trim();
    }
    if (inviteChannelId.trim().length > 0) {
      body['inviteChannelId'] = inviteChannelId.trim();
    }
    if (inviteChannelName.trim().length > 0) {
      body['inviteChannelName'] = inviteChannelName.trim();
    }
    return this.postJson<DmSendResult>(
      OpenMeetingEndpoints.DM_SEND,
      body,
      (data: Record<string, Object>): DmSendResult | null => OpenMeetingJsonParsers.parseDmSendResult(data)
    );
  }

  public async upsertContactRelationFlags(
    ownerUserId: string,
    targetUserId: string,
    isIntimate?: boolean,
    isBlocked?: boolean,
    isFavorite?: boolean
  ): Promise<HttpApiResult<boolean>> {
    const body: Record<string, Object> = {};
    body['ownerUserID'] = ownerUserId.trim();
    body['targetUserID'] = targetUserId.trim();
    if (isIntimate !== undefined) {
      body['isIntimate'] = isIntimate;
    }
    if (isBlocked !== undefined) {
      body['isBlocked'] = isBlocked;
    }
    if (isFavorite !== undefined) {
      body['isFavorite'] = isFavorite;
    }
    return this.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_UPSERT_RELATION,
      body,
      (_data: Record<string, Object>): boolean => true
    );
  }

  private notifyAuthRejectionIfNeeded(
    requestRevision: number,
    httpStatus: number,
    errCode: number,
    errMsg: string
  ): void {
    if (
      requestRevision !== this.authRevision ||
      this.rejectedAtRevision === requestRevision ||
      isLocalOnlyGuestAuthSession(this.session)
    ) {
      return;
    }
    const rejectionV2: CredentialRejectionV2 = AuthRequestPolicy.classifyRejectionV2(
      httpStatus,
      errCode,
      errMsg
    );
    if (
      rejectionV2 === CredentialRejectionV2.NONE ||
      rejectionV2 === CredentialRejectionV2.TRANSIENT_BACKEND_UNAVAILABLE
    ) {
      return;
    }
    if (this.onCredentialRejectedV2 !== null) {
      this.rejectedAtRevision = requestRevision;
      this.onCredentialRejectedV2(requestRevision, rejectionV2);
      return;
    }
    const rejection: CredentialRejection = AuthRequestPolicy.classifyRejection(
      httpStatus,
      errCode,
      errMsg
    );
    if (rejection === CredentialRejection.NONE) {
      return;
    }
    this.rejectedAtRevision = requestRevision;
    if (this.onCredentialRejected !== null) {
      this.onCredentialRejected(requestRevision, rejection);
    }
    if (this.onTokenExpired !== null) {
      this.onTokenExpired(requestRevision);
    }
  }
}
