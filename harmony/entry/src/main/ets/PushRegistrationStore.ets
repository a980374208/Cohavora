// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { Ability } from '@kit.AbilityKit';
import { util } from '@kit.ArkTS';
import { preferences } from '@kit.ArkData';
import { BusinessError, Callback, deviceInfo } from '@kit.BasicServicesKit';
import { voipCall } from '@kit.CallServiceKit';
import { cryptoFramework } from '@kit.CryptoArchitectureKit';
import { image } from '@kit.ImageKit';
import { pushCommon, pushService } from '@kit.PushKit';
import { CallType, parseCallTypeWire } from 'core_model';
import { JsonFieldReader, OpenMeetingEndpoints, OpenMeetingHttpClient } from 'core_network';

const PUSH_PREFS_NAME: string = 'cohavora_push_store';
const KEY_PUSH_TOKEN: string = 'cached_push_token';
const KEY_DEVICE_ID: string = 'push_device_id';
const KEY_SYNCED_FINGERPRINT: string = 'push_synced_fingerprint';
const PUSH_PLATFORM_OHOS: string = 'ohos';
const PUSH_PROVIDER_OHOS: string = 'ohos_push';
const ERR_PUSH_ILLEGAL_IDENTITY: number = 1000900010;
const ERR_PUSH_RIGHTS_INACTIVE: number = 1000900012;

export const PUSH_WAKE_TYPE_CALL_INCOMING: string = 'call.incoming';
export const PUSH_WAKE_TYPE_CALL_CANCELLED: string = 'call.cancelled';
export const PUSH_WAKE_TYPE_CALL_TIMEOUT: string = 'call.timeout';
export const PUSH_WAKE_TYPE_CALL_ENDED: string = 'call.ended';

export interface PushWakeSignal {
  type: string;
  callId: string;
  expiresAtMs: number;
}

export function isPushWakeSignalExpired(
  signal: PushWakeSignal,
  nowMs: number = Date.now()
): boolean {
  return signal.type === PUSH_WAKE_TYPE_CALL_INCOMING &&
    signal.expiresAtMs > 0 &&
    nowMs >= signal.expiresAtMs;
}

/**
 * PushKit token manager & foreground VoIP message receiver (Decision D4).
 * Explicitly catches AGC unsigned/unactivated error codes (1000900010 / 1000900012)
 * so unconfigured local builds degrade cleanly to AVSession + notification without throwing.
 */
export class PushRegistrationStore {
  private readonly prefs: preferences.Preferences;
  private readonly appId: string;
  private readonly utf8Encoder: util.TextEncoder = new util.TextEncoder('utf-8');
  private cachedToken: string = '';
  private deviceId: string = '';
  private lastSyncedFingerprint: string = '';
  private degraded: boolean = false;
  private lastErrorCode: number = 0;
  public onWakeSignal: ((signal: PushWakeSignal) => void) | null = null;
  public static onWakeSignal: ((signal: PushWakeSignal) => void) | null = null;
  private static latestStore: PushRegistrationStore | null = null;
  private static lastReportedVoipCallId: string = '';
  private static lastReportedVoipResult: Promise<boolean> | null = null;
  private static voipUiEventCallback: Callback<voipCall.VoipCallUiEventInfo> | null = null;
  private static tokenUpdateCallback: Callback<string> | null = null;

  constructor(context: Context) {
    let resolvedAppId: string = '';
    try {
      if (context.applicationInfo !== undefined && context.applicationInfo.name !== undefined) {
        resolvedAppId = context.applicationInfo.name.trim();
      }
    } catch (_appErr) {
    }
    this.appId = resolvedAppId;
    this.prefs = preferences.getPreferencesSync(context, { name: PUSH_PREFS_NAME });
    let shouldFlushPrefs: boolean = false;
    try {
      if (this.prefs.hasSync(KEY_PUSH_TOKEN)) {
        this.prefs.deleteSync(KEY_PUSH_TOKEN);
        shouldFlushPrefs = true;
      }
    } catch (_cleanErr) {
    }
    let savedId: string = String(this.prefs.getSync(KEY_DEVICE_ID, ''));
    if (savedId.length === 0) {
      savedId = util.generateRandomUUID(true);
      try {
        this.prefs.putSync(KEY_DEVICE_ID, savedId);
        shouldFlushPrefs = true;
      } catch (_pErr) {}
    }
    this.deviceId = savedId;
    const storedFp: string = String(this.prefs.getSync(KEY_SYNCED_FINGERPRINT, ''));
    if (storedFp.length > 0 && storedFp.indexOf(`|${PUSH_PROVIDER_OHOS}|`) < 0) {
      this.lastSyncedFingerprint = '';
      try {
        this.prefs.deleteSync(KEY_SYNCED_FINGERPRINT);
        shouldFlushPrefs = true;
      } catch (_fpCleanErr) {}
    } else {
      this.lastSyncedFingerprint = storedFp;
    }
    if (shouldFlushPrefs) {
      this.prefs.flush().catch(() => {});
    }
    PushRegistrationStore.latestStore = this;
  }

  public getDeviceId(): string {
    return this.deviceId;
  }

  public getAppId(): string {
    return this.appId;
  }

  public getCachedToken(): string {
    return this.cachedToken;
  }

  public isDegraded(): boolean {
    return this.degraded;
  }

  public getLastErrorCode(): number {
    return this.lastErrorCode;
  }

  public static parseWakeSignal(rawPayload: string): PushWakeSignal | null {
    const root: Record<string, Object> | null = JsonFieldReader.parseRecord(rawPayload);
    if (root === null) {
      return null;
    }
    let candidate: Record<string, Object> = root;
    const rootCallId: string = JsonFieldReader.str(
      root,
      'callID',
      JsonFieldReader.str(root, 'callId')
    ).trim();
    if (rootCallId.length === 0) {
      const nestedObj: Record<string, Object> | null =
        JsonFieldReader.obj(root, 'data') ?? JsonFieldReader.obj(root, 'payload');
      if (nestedObj !== null) {
        candidate = nestedObj;
      } else {
        const nestedStr: string = JsonFieldReader.str(
          root,
          'data',
          JsonFieldReader.str(root, 'payload')
        ).trim();
        if (nestedStr.length > 0) {
          const parsedNested: Record<string, Object> | null = JsonFieldReader.parseRecord(nestedStr);
          if (parsedNested !== null) {
            candidate = parsedNested;
          }
        }
      }
    }
    const callId: string = JsonFieldReader.str(
      candidate,
      'callID',
      JsonFieldReader.str(candidate, 'callId')
    ).trim();
    if (callId.length === 0) {
      return null;
    }
    const rawType: string = JsonFieldReader.str(
      candidate,
      'type',
      JsonFieldReader.str(
        candidate,
        'event',
        JsonFieldReader.str(root, 'type', JsonFieldReader.str(root, 'event'))
      )
    ).trim();
    const resolvedType: string = rawType.length > 0 ? rawType : PUSH_WAKE_TYPE_CALL_INCOMING;
    const rawExpires: number = JsonFieldReader.num(
      candidate,
      'expiresAtMs',
      JsonFieldReader.num(root, 'expiresAtMs', 0)
    );
    const expiresAtMs: number = Number.isFinite(rawExpires) && rawExpires > 0 ? rawExpires : 0;
    return {
      type: resolvedType,
      callId: callId,
      expiresAtMs: expiresAtMs
    };
  }

  private static dispatchWakeSignal(
    rawPayload: string,
    targetStore: PushRegistrationStore | null
  ): PushWakeSignal | null {
    const signal: PushWakeSignal | null = PushRegistrationStore.parseWakeSignal(rawPayload);
    if (signal === null) {
      return null;
    }
    if (PushRegistrationStore.onWakeSignal !== null) {
      PushRegistrationStore.onWakeSignal(signal);
    }
    if (targetStore !== null && targetStore.onWakeSignal !== null) {
      targetStore.onWakeSignal(signal);
    }
    if (
      PushRegistrationStore.latestStore !== null &&
      PushRegistrationStore.latestStore !== targetStore &&
      PushRegistrationStore.latestStore.onWakeSignal !== null
    ) {
      PushRegistrationStore.latestStore.onWakeSignal(signal);
    }
    return signal;
  }

  public static emitWakeSignal(rawPayload: string): PushWakeSignal | null {
    return PushRegistrationStore.dispatchWakeSignal(rawPayload, null);
  }

  public emitWakeSignal(rawPayload: string): PushWakeSignal | null {
    return PushRegistrationStore.dispatchWakeSignal(rawPayload, this);
  }

  public static bindForegroundVoipPush(
    ability: Ability,
    onVoipWake?: (callId: string, callerUserId: string, callerName: string, callType: CallType) => void
  ): void {
    try {
      pushService.receiveMessage('VoIP', ability, (payload: pushCommon.PushPayload) => {
        const signal: PushWakeSignal | null = PushRegistrationStore.emitWakeSignal(payload.data);
        if (
          signal !== null &&
          onVoipWake !== undefined &&
          PushRegistrationStore.onWakeSignal === null &&
          (PushRegistrationStore.latestStore === null ||
            PushRegistrationStore.latestStore.onWakeSignal === null) &&
          signal.type === PUSH_WAKE_TYPE_CALL_INCOMING &&
          !isPushWakeSignalExpired(signal)
        ) {
          const parsed: Record<string, Object> | null = JsonFieldReader.parseRecord(payload.data);
          const callerUserId: string = parsed !== null
            ? JsonFieldReader.str(parsed, 'callerUserID', JsonFieldReader.str(parsed, 'callerUserId')).trim()
            : '';
          const callerName: string = parsed !== null
            ? JsonFieldReader.str(parsed, 'callerNickname', callerUserId)
            : '';
          const mediaRaw: string = parsed !== null
            ? JsonFieldReader.str(parsed, 'mediaType', 'video')
            : 'video';
          const callType: CallType = parseCallTypeWire(mediaRaw);
          if (callType !== CallType.UNKNOWN) {
            onVoipWake(signal.callId, callerUserId, callerName, callType);
          }
        }
      });
    } catch (_err) {
      // Unconfigured / unsigned environment degrades to WS event stream + local notification.
    }
  }

  public static bindVoipCallUiEvents(
    onUiEvent: (info: voipCall.VoipCallUiEventInfo) => void
  ): void {
    PushRegistrationStore.unbindVoipCallUiEvents();
    const cb: Callback<voipCall.VoipCallUiEventInfo> = (info: voipCall.VoipCallUiEventInfo) => {
      if (PushRegistrationStore.voipUiEventCallback !== cb) {
        return;
      }
      if (info === undefined || info === null || info.voipCallUiEvent === undefined) {
        return;
      }
      onUiEvent(info);
    };
    PushRegistrationStore.voipUiEventCallback = cb;
    try {
      voipCall.on('voipCallUiEvent', cb);
    } catch (_err) {
      PushRegistrationStore.voipUiEventCallback = null;
    }
  }

  public static unbindVoipCallUiEvents(): void {
    const wasBound: boolean = PushRegistrationStore.voipUiEventCallback !== null;
    PushRegistrationStore.voipUiEventCallback = null;
    if (wasBound) {
      try {
        voipCall.off('voipCallUiEvent');
      } catch (_err) {
      }
    }
  }

  public static bindTokenUpdate(
    ability: Ability,
    onTokenUpdated: (token: string) => void
  ): void {
    if (deviceInfo.sdkApiVersion < 18) {
      return;
    }
    PushRegistrationStore.unbindTokenUpdate();
    const cb: Callback<string> = (token: string) => {
      if (PushRegistrationStore.tokenUpdateCallback !== cb) {
        return;
      }
      if (typeof token === 'string' && token.length > 0) {
        onTokenUpdated(token);
      }
    };
    PushRegistrationStore.tokenUpdateCallback = cb;
    try {
      pushService.on('tokenUpdate', ability, cb);
    } catch (_err) {
      PushRegistrationStore.tokenUpdateCallback = null;
    }
  }

  public static unbindTokenUpdate(): void {
    if (deviceInfo.sdkApiVersion < 18) {
      PushRegistrationStore.tokenUpdateCallback = null;
      return;
    }
    const cb: Callback<string> | null = PushRegistrationStore.tokenUpdateCallback;
    PushRegistrationStore.tokenUpdateCallback = null;
    if (cb !== null) {
      try {
        pushService.off('tokenUpdate', cb);
      } catch (_err) {
      }
    }
  }

  public async handleUpdatedToken(
    token: string,
    httpClient: OpenMeetingHttpClient,
    userId: string,
    serverBaseUrl: string = ''
  ): Promise<void> {
    const cleanToken: string = token.trim();
    if (cleanToken.length === 0) {
      return;
    }
    if (cleanToken !== this.cachedToken) {
      this.cachedToken = cleanToken;
      this.degraded = false;
      this.lastErrorCode = 0;
      await this.clearSyncedFingerprint();
    }
    if (userId.trim().length > 0) {
      await this.syncToServer(httpClient, userId, serverBaseUrl, cleanToken);
    }
  }

  public async refreshTokenAndRegister(
    httpClient: OpenMeetingHttpClient,
    userId: string,
    serverBaseUrl: string = ''
  ): Promise<string> {
    if (userId.trim().length === 0) {
      return '';
    }
    try {
      const token: string = (await pushService.getToken()).trim();
      if (token.length > 0) {
        this.cachedToken = token;
        this.degraded = false;
        this.lastErrorCode = 0;
        await this.syncToServer(httpClient, userId, serverBaseUrl, token);
        return token;
      }
    } catch (err) {
      const bErr = err as BusinessError;
      const code: number = typeof bErr.code === 'number' ? bErr.code : -1;
      this.lastErrorCode = code;
      if (code === ERR_PUSH_ILLEGAL_IDENTITY || code === ERR_PUSH_RIGHTS_INACTIVE) {
        this.degraded = true;
      }
    }
    if (this.cachedToken.length > 0 && !this.degraded) {
      await this.syncToServer(httpClient, userId, serverBaseUrl, this.cachedToken);
    }
    return this.cachedToken;
  }

  public static async reportSystemIncomingCall(
    callId: string,
    userName: string,
    isVideo: boolean
  ): Promise<boolean> {
    if (callId.length === 0) {
      return false;
    }
    const previous = PushRegistrationStore.lastReportedVoipResult;
    if (PushRegistrationStore.lastReportedVoipCallId === callId && previous !== null) {
      return previous;
    }
    const report = PushRegistrationStore.publishSystemIncomingCall(callId, userName, isVideo);
    PushRegistrationStore.lastReportedVoipCallId = callId;
    PushRegistrationStore.lastReportedVoipResult = report;
    return report;
  }

  private static async publishSystemIncomingCall(callId: string, userName: string, isVideo: boolean): Promise<boolean> {
    let avatar: image.PixelMap | null = null;
    try {
      const pixels: ArrayBuffer = new ArrayBuffer(4 * 4 * 4);
      const view: Uint8Array = new Uint8Array(pixels);
      for (let i: number = 0; i < 16; i++) {
        view[i * 4] = 0x10;
        view[i * 4 + 1] = 0xB9;
        view[i * 4 + 2] = 0x81;
        view[i * 4 + 3] = 0xFF;
      }
      avatar = image.createPixelMapSync(pixels, {
        size: { width: 4, height: 4 },
        pixelFormat: image.PixelMapFormat.RGBA_8888,
        editable: true
      });
      const reason: voipCall.ErrorReason = await voipCall.reportIncomingCall({
        callId: callId,
        voipCallType: isVideo ? voipCall.VoipCallType.VOIP_CALL_VIDEO : voipCall.VoipCallType.VOIP_CALL_VOICE,
        userName: userName.length > 0 ? userName : 'Cohavora Call',
        userProfile: avatar,
        abilityName: 'EntryAbility',
        voipCallState: voipCall.VoipCallState.VOIP_CALL_STATE_RINGING,
        showBannerForIncomingCall: true
      });
      return reason === voipCall.ErrorReason.ERROR_NONE;
    } catch (_err) {
      return false;
    } finally {
      if (avatar !== null) {
        try {
          await avatar.release();
        } catch (_relErr) {
        }
      }
    }
  }

  public static async reportCallState(
    callId: string,
    callState: voipCall.VoipCallState,
    isVideo?: boolean
  ): Promise<void> {
    if (callId.length === 0) {
      return;
    }
    const report = PushRegistrationStore.lastReportedVoipResult;
    try {
      if (isVideo !== undefined) {
        await voipCall.reportCallStateChange(
          callId,
          callState,
          isVideo ? voipCall.VoipCallType.VOIP_CALL_VIDEO : voipCall.VoipCallType.VOIP_CALL_VOICE
        );
      } else {
        await voipCall.reportCallStateChange(callId, callState);
      }
    } catch (_err) {
    }
    if (callState === voipCall.VoipCallState.VOIP_CALL_STATE_DISCONNECTED &&
      report === PushRegistrationStore.lastReportedVoipResult) {
      PushRegistrationStore.clearReportedIncomingCall(callId);
    }
  }

  public static async reportCallAudio(
    callId: string,
    audioEvent: voipCall.CallAudioEvent
  ): Promise<void> {
    if (callId.length === 0) {
      return;
    }
    try {
      await voipCall.reportCallAudioEventChange(callId, audioEvent);
    } catch (_err) {
    }
  }

  public static clearReportedIncomingCall(callId: string = ''): void {
    if (callId.length === 0 || PushRegistrationStore.lastReportedVoipCallId === callId) {
      PushRegistrationStore.lastReportedVoipCallId = '';
      PushRegistrationStore.lastReportedVoipResult = null;
    }
  }

  private static normalizeBaseUrl(rawUrl: string): string {
    let trimmed: string = rawUrl.trim();
    while (trimmed.endsWith('/')) {
      trimmed = trimmed.substring(0, trimmed.length - 1);
    }
    return trimmed;
  }

  private async sha256Hex(input: string): Promise<string> {
    const md: cryptoFramework.Md = cryptoFramework.createMd('SHA256');
    const bytes: Uint8Array = this.utf8Encoder.encodeInto(input);
    await md.update({ data: bytes });
    const digestBlob: cryptoFramework.DataBlob = await md.digest();
    const outBytes: Uint8Array = digestBlob.data;
    let hex: string = '';
    for (let i: number = 0; i < outBytes.length; i++) {
      const b: number = outBytes[i];
      hex += (b < 16 ? '0' : '') + b.toString(16);
    }
    return hex;
  }

  private async buildFingerprint(
    userId: string,
    serverBaseUrl: string,
    token: string
  ): Promise<string> {
    const uid: string = userId.trim();
    const base: string = PushRegistrationStore.normalizeBaseUrl(serverBaseUrl);
    const tok: string = token.trim();
    if (uid.length === 0 || tok.length === 0) {
      return '';
    }
    const tokenDigest: string = await this.sha256Hex(tok);
    return `${uid}|${base}|${PUSH_PROVIDER_OHOS}|${tokenDigest}`;
  }

  public async clearSyncedFingerprint(): Promise<void> {
    this.lastSyncedFingerprint = '';
    try {
      this.prefs.deleteSync(KEY_SYNCED_FINGERPRINT);
      if (this.prefs.hasSync(KEY_PUSH_TOKEN)) {
        this.prefs.deleteSync(KEY_PUSH_TOKEN);
      }
      await this.prefs.flush();
    } catch (_delErr) {
    }
  }

  public async syncToServer(
    httpClient: OpenMeetingHttpClient,
    userId: string,
    serverBaseUrl: string = '',
    token: string = ''
  ): Promise<boolean> {
    const resolvedToken: string = token.trim().length > 0 ? token.trim() : this.cachedToken;
    if (userId.trim().length === 0 || resolvedToken.length === 0) {
      return false;
    }
    return this.reportTokenToServer(httpClient, userId, resolvedToken, serverBaseUrl);
  }

  private buildPushBody(userId: string, pushToken: string): Record<string, Object> {
    const body: Record<string, Object> = {};
    body['userID'] = userId.trim();
    body['deviceID'] = this.deviceId;
    body['platform'] = PUSH_PLATFORM_OHOS;
    body['provider'] = PUSH_PROVIDER_OHOS;
    body['token'] = pushToken.trim();
    body['appID'] = this.appId;
    return body;
  }

  private async reportTokenToServer(
    httpClient: OpenMeetingHttpClient,
    userId: string,
    token: string,
    serverBaseUrl: string = ''
  ): Promise<boolean> {
    const explicitBaseUrl: string = serverBaseUrl.trim();
    const effectiveBaseUrl: string = explicitBaseUrl.length > 0
      ? explicitBaseUrl
      : httpClient.currentBaseUrl();
    let fingerprint: string = '';
    try {
      fingerprint = await this.buildFingerprint(userId, effectiveBaseUrl, token);
    } catch (_hashErr) {
      return false;
    }
    if (fingerprint.length === 0) {
      return false;
    }
    if (fingerprint === this.lastSyncedFingerprint) {
      return true;
    }
    try {
      const body: Record<string, Object> = this.buildPushBody(userId, token);
      const res = await httpClient.postJson<boolean>(
        OpenMeetingEndpoints.USER_REGISTER_PUSH_TOKEN,
        body,
        (_r: Record<string, Object>) => true,
        explicitBaseUrl
      );
      if (res.ok) {
        this.lastSyncedFingerprint = fingerprint;
        try {
          this.prefs.putSync(KEY_SYNCED_FINGERPRINT, fingerprint);
          await this.prefs.flush();
        } catch (_fpErr) {}
        return true;
      }
      return false;
    } catch (_err) {
      return false;
    }
  }

  public async unregister(httpClient: OpenMeetingHttpClient, userId: string): Promise<void> {
    const pushToken: string = this.cachedToken;
    const hadSynced: boolean = this.lastSyncedFingerprint.length > 0;
    await this.clearSyncedFingerprint();
    if (userId.trim().length === 0 || (pushToken.length === 0 && !hadSynced)) {
      return;
    }
    try {
      const body: Record<string, Object> = this.buildPushBody(userId, pushToken);
      await httpClient.postJson<boolean>(
        OpenMeetingEndpoints.USER_UNREGISTER_PUSH_TOKEN,
        body,
        (_r: Record<string, Object>) => true
      );
    } catch (_err) {}
  }

  public unregisterDetached(
    httpClient: OpenMeetingHttpClient,
    serverBaseUrl: string,
    token: string,
    userId: string
  ): void {
    const pushToken: string = this.cachedToken;
    const hadSynced: boolean = this.lastSyncedFingerprint.length > 0;
    this.clearSyncedFingerprint().catch(() => {});
    if (userId.trim().length === 0 || token.trim().length === 0 || (pushToken.length === 0 && !hadSynced)) {
      return;
    }
    httpClient.unregisterDetachedPushToken(
      serverBaseUrl,
      token,
      userId.trim(),
      this.deviceId,
      pushToken,
      this.appId
    );
  }
}
