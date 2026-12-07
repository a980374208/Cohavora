// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { rcp } from '@kit.RemoteCommunicationKit';
import { JSON, util } from '@kit.ArkTS';
import { BusinessError, deviceInfo } from '@kit.BasicServicesKit';
import { fileIo as fs } from '@kit.CoreFileKit';
import { cert } from '@kit.DeviceCertificateKit';
import { BusinessNativeBridge } from 'core_kernel';
import { AuthSession, OpenMeetingErrorFormatter } from 'core_model';
import { AuthRequestPolicy, CredentialRejection } from './AuthRequestPolicy';
import { AgentStatusResult, AgentTokenResult, JsonFieldReader, OpenMeetingJsonParsers } from './OpenMeetingJsonParsers';
import { OpenMeetingEndpoints } from './OpenMeetingEndpoints';
import { SafeLogRedactor } from './SafeLogRedactor';
import { ServiceEndpointEvaluation, ServiceEndpointPolicy } from './ServiceEndpointPolicy';

const RCP_ERR_SESSION_CLOSED: number = 1007900993;
const USER_CA_DIRS: Array<string> = [
  '/data/certificates/user_cacerts/0',
  '/data/certificates/user_cacerts'
];
const MAX_USER_CA_FILES: number = 64;
const MAX_SINGLE_CERT_BYTES: number = 256 * 1024;
const USER_CA_CACHE_TTL_MS: number = 30000;
const IPV4_REGEX: RegExp = /^\d{1,3}(?:\.\d{1,3}){3}$/;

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

interface SinglePostOutcome<T> {
  result: HttpApiResult<T>;
  transientPreResponse: boolean;
}

/**
 * OpenMeeting REST & SSE client built on @kit.RemoteCommunicationKit long-lived rcp.Session pool.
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
      } catch (_err) {
      }
    }
  }

  private static isIpLiteral(host: string): boolean {
    return IPV4_REGEX.test(host) || host.indexOf(':') >= 0;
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
      } catch (_dirErr) {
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
          } catch (_derErr) {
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

  private matchesSanIp(rawEntry: Uint8Array, expectedHost: string): boolean {
    const cleanHost: string = expectedHost.trim().toLowerCase();
    if (cleanHost.length === 0) {
      return false;
    }
    if (rawEntry.length === 4) {
      const ipv4: string = `${rawEntry[0]}.${rawEntry[1]}.${rawEntry[2]}.${rawEntry[3]}`;
      if (ipv4 === cleanHost) {
        return true;
      }
    }
    const decoded: string = this.utf8Decoder.decodeToString(rawEntry)
      .split('\u0000')
      .join('')
      .trim()
      .toLowerCase();
    const parts: string[] = decoded.split(',');
    for (let i: number = 0; i < parts.length; i++) {
      const token: string = parts[i].trim();
      if (
        token === cleanHost ||
        token === `ip:${cleanHost}` ||
        token === `ip address:${cleanHost}`
      ) {
        return true;
      }
    }
    return false;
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
          const certs: Array<cert.X509Cert> = chain.getCertList();
          if (certs.length === 0) {
            return false;
          }
          const sanData = certs[0].getSubjectAltNames();
          let ipMatched: boolean = false;
          if (sanData !== null && sanData.data !== undefined) {
            for (let i: number = 0; i < sanData.data.length; i++) {
              if (this.matchesSanIp(sanData.data[i], ctx.host)) {
                ipMatched = true;
                break;
              }
            }
          }
          if (!ipMatched) {
            return false;
          }
        }
        return true;
      } catch (_valErr) {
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
    }
    return evalResult;
  }

  public setSession(nextSession: AuthSession | null): number {
    this.authRevision += 1;
    this.rejectedAtRevision = -1;
    this.session = nextSession;
    if (nextSession !== null && nextSession.serverBaseUrl.length > 0) {
      this.configureEndpoint(nextSession.serverBaseUrl, nextSession.allowHttpCleartext);
    }
    return this.authRevision;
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
      // Only retry transient pre-response transport failures (httpStatus === 0 && errCode === -1).
      if (
        lastError.ok ||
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
    this.sendDetachedPostAsync(fullUrl, headers, bodyText).catch(() => {});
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
    } catch (_err) {
    } finally {
      if (detachedSession !== null) {
        try {
          detachedSession.close();
        } catch (_closeErr) {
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
        this.notifyAuthRejectionIfNeeded(requestRevision, resp.statusCode, errCode, errMsg);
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
    const token: string = this.session !== null ? this.session.imToken : '';
    const opId: string = util.generateRandomUUID(true);
    const fullUrl: string = `${targetEval.canonicalUrl}${path}`;
    const headers: Record<string, string> = AuthRequestPolicy.buildRequestHeaders(token, opId);
    headers['Accept'] = 'text/event-stream';

    const rcpHeaders: rcp.RequestHeaders = headers;
    const req: rcp.Request = new rcp.Request(fullUrl, 'POST', rcpHeaders, JSON.stringify(bodyObject));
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

  private notifyAuthRejectionIfNeeded(
    requestRevision: number,
    httpStatus: number,
    errCode: number,
    errMsg: string
  ): void {
    if (requestRevision !== this.authRevision || this.rejectedAtRevision === requestRevision) {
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
