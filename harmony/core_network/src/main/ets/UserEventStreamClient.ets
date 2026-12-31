// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { webSocket } from '@kit.NetworkKit';
import { BusinessError, deviceInfo } from '@kit.BasicServicesKit';
import { JSON, util } from '@kit.ArkTS';
import { BusinessNativeBridge, CohavoraLogger, NativePresencePlanResult, NativeRetrySchedule } from 'core_kernel';
import {
  ActiveSessionInfo,
  CallInviteMessage,
  ContactPresenceEntry,
  UserPresenceStatus
} from 'core_model';
import { AuthRequestPolicy, CredentialRejectionV2 } from './AuthRequestPolicy';
import { TokenRefreshOutcome, TokenRefreshStatus } from './OpenMeetingHttpClient';
import { OpenMeetingEndpoints } from './OpenMeetingEndpoints';
import { JsonFieldReader, OpenMeetingJsonParsers } from './OpenMeetingJsonParsers';

export enum EventStreamConnectionState {
  DISCONNECTED = 'disconnected',
  CONNECTING = 'connecting',
  CONNECTED = 'connected',
  RECONNECTING = 'reconnecting'
}

// Matches cohavora::net_protocol::EventStreamFrameType in src/core/net_protocol/user_event_stream_protocol.h.
enum NativeEventStreamFrameCode {
  UNKNOWN = 0,
  HELLO_OK = 1,
  PONG = 2,
  SESSION_KICKED = 3,
  CONTACT_RELATION_UPDATED = 4,
  CONTACT_REQUEST_RECEIVED = 5,
  CONTACT_REQUEST_HANDLED = 6,
  ORG_TREE_UPDATED = 7,
  MEETING_INVITED = 8,
  PRESENCE_CHANGED_BATCH = 9,
  CALL_INCOMING = 10,
  CALL_ACCEPTED = 11,
  CALL_REJECTED = 12,
  CALL_CANCELLED = 13,
  CALL_TIMEOUT = 14,
  SESSION_DEVICES_CHANGED = 15,
  CALL_HANDLED_ELSEWHERE = 16,
  GUILD_JOINED = 17,
  GUILD_LEFT = 18,
  GUILD_STRUCTURE_UPDATED = 19,
  GUILD_MEMBER_ROLE_UPDATED = 20,
  GUILD_VOICE_STATE_UPDATED = 21,
  CHANNEL_MESSAGE_CREATED = 22,
  CHANNEL_MESSAGE_UPDATED = 23,
  CHANNEL_MESSAGE_DELETED = 24,
  DM_MESSAGE_CREATED = 25
}

export enum UserStreamEventKind {
  HELLO = 'hello',
  SYNC_SEQ_ADVANCED = 'sync_seq_advanced',
  SESSION_KICKED = 'session_kicked',
  SESSION_AUTH_REJECTED = 'session_auth_rejected',
  SESSION_DEVICES_CHANGED = 'session_devices_changed',
  CONTACT_RELATION_UPDATED = 'contact_relation_updated',
  CONTACT_REQUEST_RECEIVED = 'contact_request_received',
  CONTACT_REQUEST_HANDLED = 'contact_request_handled',
  ORG_TREE_UPDATED = 'org_tree_updated',
  MEETING_INVITED = 'meeting_invited',
  PRESENCE_BATCH = 'presence_batch',
  CALL_INCOMING = 'call_incoming',
  CALL_ACCEPTED = 'call_accepted',
  CALL_REJECTED = 'call_rejected',
  CALL_CANCELLED = 'call_cancelled',
  CALL_TIMEOUT = 'call_timeout',
  CALL_HANDLED_ELSEWHERE = 'call_handled_elsewhere',
  GUILD_JOINED = 'guild_joined',
  GUILD_LEFT = 'guild_left',
  GUILD_STRUCTURE_UPDATED = 'guild_structure_updated',
  GUILD_MEMBER_ROLE_UPDATED = 'guild_member_role_updated',
  GUILD_VOICE_STATE_UPDATED = 'guild_voice_state_updated',
  CHANNEL_MESSAGE_CREATED = 'channel_message_created',
  CHANNEL_MESSAGE_UPDATED = 'channel_message_updated',
  CHANNEL_MESSAGE_DELETED = 'channel_message_deleted',
  DM_MESSAGE_CREATED = 'dm_message_created'
}

export interface UserStreamEvent {
  kind: UserStreamEventKind;
  seq: number;
  latestSeq: number;
  syncResetRequired: boolean;
  reason: string;
  treeVersion: number;
  presenceItems: Array<ContactPresenceEntry>;
  callInvite: CallInviteMessage | null;
  rawPayloadJson: string;
  activeSessions?: Array<ActiveSessionInfo>;
  handledCallId?: string;
  handledAction?: string;
  handledSessionId?: string;
}

export type UserStreamEventListener = (event: UserStreamEvent) => void;
export type EventStreamStateListener = (state: EventStreamConnectionState) => void;
export type WsTokenRefreshNeededHandler = (failedToken: string) => Promise<TokenRefreshOutcome>;

const WS_CLOSE_SESSION_KICKED: number = 4001;
const HEARTBEAT_INTERVAL_MS: number = 20000;
const HEARTBEAT_SILENCE_TIMEOUT_MS: number = HEARTBEAT_INTERVAL_MS * 2 + 10000;
const FOREGROUND_PROBE_TIMEOUT_MS: number = 4000;

/**
 * UserEventStream WebSocket client backed by @kit.NetworkKit webSocket and C11 retry backoff.
 * Connects to /ws/events?since_seq=<N> with token + operationID HTTP headers and proxy='no-proxy'.
 */
export class UserEventStreamClient {
  private ws: webSocket.WebSocket | null = null;
  private connectionSerial: number = 0;
  private activeAuthGen: number = 0;
  private activeBaseUrl: string = '';
  private activeToken: string = '';
  private lastSeq: number = 0;
  private retryAttempt: number = 0;
  private manualStatusWire: string = UserPresenceStatus.ONLINE;
  private state: EventStreamConnectionState = EventStreamConnectionState.DISCONNECTED;
  private heartbeatTimerId: number = -1;
  private reconnectTimerId: number = -1;
  private probeTimerId: number = -1;
  private lastWsActivityMs: number = 0;
  private presenceHandle: number = 0;
  private viewportTimerId: number = -1;
  private customCaPath: string = '';
  private watchedGuildIds: Array<string> = [];
  private hasWatchedGuilds: boolean = false;
  private onRecoverableAccessExpired: WsTokenRefreshNeededHandler | null = null;

  private eventListeners: Array<UserStreamEventListener> = [];
  private stateListeners: Array<EventStreamStateListener> = [];

  public setRecoverableAccessExpiredHandler(handler: WsTokenRefreshNeededHandler | null): void {
    this.onRecoverableAccessExpired = handler;
  }

  public setTrustCaBundlePath(caPath: string): void {
    const clean: string = caPath.trim();
    if (this.customCaPath === clean) {
      return;
    }
    this.customCaPath = clean;
    if (
      this.activeToken.trim().length > 0 &&
      this.activeBaseUrl.trim().length > 0 &&
      this.state !== EventStreamConnectionState.DISCONNECTED
    ) {
      this.clearTimers();
      this.closeCurrentSocket('tls_ca_policy_changed');
      this.retryAttempt = 0;
      this.connectionSerial += 1;
      this.openConnection(this.connectionSerial, this.activeAuthGen, false);
    }
  }

  public updateToken(nextToken: string): void {
    if (nextToken.trim().length > 0) {
      this.activeToken = nextToken;
    }
  }

  public addEventListener(listener: UserStreamEventListener): void {
    if (this.eventListeners.indexOf(listener) < 0) {
      this.eventListeners.push(listener);
    }
  }

  public removeEventListener(listener: UserStreamEventListener): void {
    const idx: number = this.eventListeners.indexOf(listener);
    if (idx >= 0) {
      this.eventListeners.splice(idx, 1);
    }
  }

  public addStateListener(listener: EventStreamStateListener): void {
    if (this.stateListeners.indexOf(listener) < 0) {
      this.stateListeners.push(listener);
    }
  }

  public getState(): EventStreamConnectionState {
    return this.state;
  }

  public getLastSeq(): number {
    return this.lastSeq;
  }

  public reconnectNow(forceProbeIfConnected: boolean = true): void {
    if (this.activeToken.trim().length === 0 || this.activeBaseUrl.trim().length === 0) {
      return;
    }
    if (this.state === EventStreamConnectionState.CONNECTED && this.ws !== null) {
      if (!forceProbeIfConnected) {
        return;
      }
      this.triggerForegroundProbe();
      return;
    }
    this.clearTimers();
    this.closeCurrentSocket('reconnect_now');
    this.retryAttempt = 0;
    this.connectionSerial += 1;
    this.openConnection(this.connectionSerial, this.activeAuthGen, false);
  }

  private triggerForegroundProbe(): void {
    const targetWs: webSocket.WebSocket | null = this.ws;
    if (targetWs === null || this.state !== EventStreamConnectionState.CONNECTED) {
      return;
    }
    const serial: number = this.connectionSerial;
    const authGen: number = this.activeAuthGen;
    this.clearProbeTimer();
    this.probeTimerId = setTimeout(() => {
      this.probeTimerId = -1;
      this.handleProbeFailure(serial, authGen, targetWs);
    }, FOREGROUND_PROBE_TIMEOUT_MS);

    const pingMap: Record<string, string> = {};
    pingMap['type'] = 'ping';
    pingMap['manualStatus'] = this.manualStatusWire;
    try {
      targetWs.send(JSON.stringify(pingMap)).then((sent: boolean) => {
        if (!sent) {
          this.handleProbeFailure(serial, authGen, targetWs);
        }
      }).catch((sendErr: Object) => {
        CohavoraLogger.warn('UserEventStream', 'probeSendReject', sendErr);
        this.handleProbeFailure(serial, authGen, targetWs);
      });
    } catch (err) {
      CohavoraLogger.warn('UserEventStream', 'probeSendThrow', err as Object);
      this.handleProbeFailure(serial, authGen, targetWs);
    }
  }

  private handleProbeFailure(serial: number, authGen: number, targetWs: webSocket.WebSocket): void {
    if (
      serial !== this.connectionSerial ||
      authGen !== this.activeAuthGen ||
      this.ws !== targetWs ||
      this.state !== EventStreamConnectionState.CONNECTED
    ) {
      return;
    }
    this.clearTimers();
    this.closeCurrentSocket('probe_timeout');
    this.retryAttempt = 0;
    this.connectionSerial += 1;
    this.openConnection(this.connectionSerial, this.activeAuthGen, false);
  }

  private closeCurrentSocket(reason: string): void {
    const currentWs: webSocket.WebSocket | null = this.ws;
    this.ws = null;
    if (currentWs !== null) {
      try {
        currentWs.close({ code: 1000, reason: reason }).catch((closeErr: Object) => {
          CohavoraLogger.debug(
            'UserEventStream',
            'closeSocketAsync',
            CohavoraLogger.formatSafeError(closeErr)
          );
        });
      } catch (closeSyncErr) {
        CohavoraLogger.debug(
          'UserEventStream',
          'closeSocketSync',
          CohavoraLogger.formatSafeError(closeSyncErr as Object)
        );
      }
    }
  }

  public start(baseUrl: string, token: string, sinceSeq: number, authGen: number): void {
    this.stop();
    this.activeBaseUrl = baseUrl;
    this.activeToken = token;
    this.lastSeq = Math.max(0, sinceSeq);
    this.activeAuthGen = authGen;
    this.presenceHandle = BusinessNativeBridge.presenceWatchCreate(authGen);
    this.retryAttempt = 0;
    this.connectionSerial += 1;
    this.openConnection(this.connectionSerial, authGen, true);
  }

  public stop(): void {
    this.connectionSerial += 1;
    this.clearTimers();
    this.closeCurrentSocket('client_stop');
    this.activeToken = '';
    this.watchedGuildIds = [];
    this.hasWatchedGuilds = false;
    if (this.presenceHandle > 0) {
      BusinessNativeBridge.presenceWatchDestroy(this.presenceHandle);
      this.presenceHandle = 0;
    }
    this.setState(EventStreamConnectionState.DISCONNECTED);
  }

  public setManualPresenceStatus(status: UserPresenceStatus): void {
    this.manualStatusWire = status === UserPresenceStatus.BUSY ? 'away' : 'online';
    if (this.state === EventStreamConnectionState.CONNECTED) {
      this.sendPingFrame();
    }
  }

  public sendPresenceWatch(fixedUserIds: Array<string>, viewportUserIds: Array<string>): void {
    const handle = this.presenceHandle;
    if (handle === 0) return;
    const socket = this.ws;
    const gen = this.activeAuthGen;
    const connected = this.state === EventStreamConnectionState.CONNECTED && socket !== null;
    // Stage the page first: a changed fixed set dispatches both lists together.
    const delay = BusinessNativeBridge.presenceSetViewportIds(handle, gen, 0, viewportUserIds);
    const plan = BusinessNativeBridge.presenceSetFixedIds(handle, gen, fixedUserIds, connected);
    if (!connected || socket === null) return;
    this.clearViewportTimer();
    if (plan.shouldSend) {
      this.writePresenceWatch(socket, plan);
    } else if (delay >= 0) {
      this.viewportTimerId = setTimeout(() => {
        if (this.ws !== socket || this.presenceHandle !== handle) return;
        this.viewportTimerId = -1;
        const pending = BusinessNativeBridge.presenceFlushIfDue(handle, gen, Date.now(), true, true);
        if (pending.shouldSend) this.writePresenceWatch(socket, pending);
      }, delay);
    }
  }

  public sendGuildWatch(guildIds: Array<string>): void {
    const cleaned: Array<string> = [];
    const seen: Set<string> = new Set<string>();
    for (let i: number = 0; i < guildIds.length; i++) {
      const id: string = guildIds[i].trim();
      if (id.length > 0 && !seen.has(id)) {
        seen.add(id);
        cleaned.push(id);
      }
    }
    this.watchedGuildIds = cleaned;
    this.hasWatchedGuilds = true;
    const socket: webSocket.WebSocket | null = this.ws;
    if (this.state === EventStreamConnectionState.CONNECTED && socket !== null) {
      this.writeGuildWatch(socket, cleaned);
    }
  }

  private writeGuildWatch(socket: webSocket.WebSocket, guildIds: Array<string>): void {
    const frameJson: string = BusinessNativeBridge.guildBuildWatchFrameJson(guildIds);
    if (frameJson.length === 0) {
      return;
    }
    socket.send(frameJson).catch((err: Object) => {
      CohavoraLogger.warn('UserEventStream', 'sendGuildWatch', err);
    });
  }

  private openConnection(serial: number, authGen: number, initial: boolean): void {
    if (serial !== this.connectionSerial) {
      return;
    }
    const wsUrl: string = OpenMeetingEndpoints.buildUserEventsWebSocketUrl(
      this.activeBaseUrl,
      this.lastSeq
    );
    if (wsUrl.length === 0 || this.activeToken.trim().length === 0) {
      this.setState(EventStreamConnectionState.DISCONNECTED);
      return;
    }

    this.setState(
      initial ? EventStreamConnectionState.CONNECTING : EventStreamConnectionState.RECONNECTING
    );

    this.closeCurrentSocket('reopen');
    const socket: webSocket.WebSocket = webSocket.createWebSocket();
    this.ws = socket;

    socket.on('open', (_err: BusinessError, _value: Object) => {
      if (serial !== this.connectionSerial || this.ws !== socket) {
        return;
      }
      this.retryAttempt = 0;
      this.lastWsActivityMs = Date.now();
      const plan = BusinessNativeBridge.presenceOnStreamConnected(this.presenceHandle, authGen);
      if (plan.shouldSend) this.writePresenceWatch(socket, plan);
      if (this.hasWatchedGuilds) {
        this.writeGuildWatch(socket, this.watchedGuildIds);
      }
      this.setState(EventStreamConnectionState.CONNECTED);
      this.startHeartbeat(serial);
    });

    socket.on('message', (_err: BusinessError, value: string | ArrayBuffer) => {
      if (serial !== this.connectionSerial || authGen !== this.activeAuthGen || this.ws !== socket) {
        return;
      }
      this.clearProbeTimer();
      this.lastWsActivityMs = Date.now();
      if (typeof value !== 'string') {
        return;
      }
      const root: Record<string, Object> | null = JsonFieldReader.parseRecord(value);
      if (root !== null) {
        this.dispatchFrame(root, serial, authGen);
      }
    });

    socket.on('close', (_err: BusinessError, closeResult: webSocket.CloseResult) => {
      if (serial !== this.connectionSerial || this.ws !== socket) {
        return;
      }
      this.ws = null;
      this.clearTimers();
      if (closeResult.code === WS_CLOSE_SESSION_KICKED) {
        this.connectionSerial += 1;
        this.setState(EventStreamConnectionState.DISCONNECTED);
        this.emitEvent({
          kind: UserStreamEventKind.SESSION_KICKED,
          seq: 0,
          latestSeq: this.lastSeq,
          syncResetRequired: false,
          reason: closeResult.reason.length > 0 ? closeResult.reason : 'duplicated_login',
          treeVersion: 0,
          presenceItems: [],
          callInvite: null,
          rawPayloadJson: '{}'
        });
        return;
      }
      this.scheduleReconnect(serial, authGen, closeResult.code, closeResult.reason);
    });

    socket.on('error', (err: BusinessError) => {
      if (serial !== this.connectionSerial || this.ws !== socket) {
        return;
      }
      this.ws = null;
      this.clearTimers();
      const rejV2: CredentialRejectionV2 = AuthRequestPolicy.classifyRejectionV2(
        err.code,
        err.code,
        err.message
      );
      if (rejV2 === CredentialRejectionV2.TRANSIENT_BACKEND_UNAVAILABLE) {
        this.scheduleReconnect(serial, authGen, err.code, err.message);
        return;
      }
      if (
        rejV2 === CredentialRejectionV2.TERMINAL_DUPLICATED_LOGIN ||
        rejV2 === CredentialRejectionV2.TERMINAL_PASSWORD_CHANGED ||
        rejV2 === CredentialRejectionV2.TERMINAL_ACCOUNT_DISABLED ||
        rejV2 === CredentialRejectionV2.TERMINAL_SESSION_REVOKED ||
        rejV2 === CredentialRejectionV2.TERMINAL_REFRESH_EXPIRED
      ) {
        this.connectionSerial += 1;
        this.setState(EventStreamConnectionState.DISCONNECTED);
        const mappedReason: string = rejV2 === CredentialRejectionV2.TERMINAL_DUPLICATED_LOGIN
          ? 'duplicated_login'
          : (rejV2 === CredentialRejectionV2.TERMINAL_PASSWORD_CHANGED
              ? 'password_changed'
              : (rejV2 === CredentialRejectionV2.TERMINAL_ACCOUNT_DISABLED
                  ? 'account_disabled'
                  : (rejV2 === CredentialRejectionV2.TERMINAL_REFRESH_EXPIRED
                      ? 'refresh_expired'
                      : 'token_revoked')));
        this.emitEvent({
          kind: UserStreamEventKind.SESSION_KICKED,
          seq: 0,
          latestSeq: this.lastSeq,
          syncResetRequired: false,
          reason: err.message.length > 0 ? err.message : mappedReason,
          treeVersion: 0,
          presenceItems: [],
          callInvite: null,
          rawPayloadJson: '{}'
        });
        return;
      }
      if (rejV2 === CredentialRejectionV2.RECOVERABLE_ACCESS_EXPIRED || err.code === 401 || err.code === 403) {
        const failedToken: string = this.activeToken;
        const refreshHandler: WsTokenRefreshNeededHandler | null = this.onRecoverableAccessExpired;
        if (refreshHandler !== null && failedToken.length > 0) {
          refreshHandler(failedToken).then((outcome: TokenRefreshOutcome) => {
            if (serial !== this.connectionSerial || authGen !== this.activeAuthGen) {
              return;
            }
            if (outcome.status === TokenRefreshStatus.REFRESHED && outcome.newToken.length > 0) {
              this.activeToken = outcome.newToken;
              this.retryAttempt = 0;
              this.connectionSerial += 1;
              this.openConnection(this.connectionSerial, this.activeAuthGen, false);
              return;
            }
            if (outcome.status === TokenRefreshStatus.TERMINAL_FAILURE) {
              this.connectionSerial += 1;
              this.setState(EventStreamConnectionState.DISCONNECTED);
              this.emitEvent({
                kind: UserStreamEventKind.SESSION_AUTH_REJECTED,
                seq: 0,
                latestSeq: this.lastSeq,
                syncResetRequired: false,
                reason: err.message.length > 0 ? err.message : 'token_expired',
                treeVersion: 0,
                presenceItems: [],
                callInvite: null,
                rawPayloadJson: '{}'
              });
              return;
            }
            this.scheduleReconnect(serial, authGen, err.code, err.message);
          }).catch((refreshErr: Object) => {
            CohavoraLogger.warn('UserEventStream', 'wsTokenRefresh', refreshErr);
            this.scheduleReconnect(serial, authGen, err.code, err.message);
          });
          return;
        }
        this.connectionSerial += 1;
        this.setState(EventStreamConnectionState.DISCONNECTED);
        this.emitEvent({
          kind: UserStreamEventKind.SESSION_AUTH_REJECTED,
          seq: 0,
          latestSeq: this.lastSeq,
          syncResetRequired: false,
          reason: err.message,
          treeVersion: 0,
          presenceItems: [],
          callInvite: null,
          rawPayloadJson: '{}'
        });
        return;
      }
      this.scheduleReconnect(serial, authGen, err.code, err.message);
    });

    const headerMap: Record<string, string> = {};
    headerMap['token'] = this.activeToken;
    headerMap['operationID'] = `ws-${util.generateRandomUUID(true)}`;

    const connectOpts: webSocket.WebSocketRequestOptions = {
      header: headerMap,
      proxy: 'no-proxy'
    };
    if (this.customCaPath.length > 0) {
      connectOpts.caPath = this.customCaPath;
    }
    if (deviceInfo.sdkApiVersion >= 21) {
      connectOpts.pingInterval = 25;
      connectOpts.pongTimeout = 10;
    }
    if (deviceInfo.sdkApiVersion >= 26) {
      connectOpts.minSupportTlsProtocol = webSocket.TlsProtocol.TLS_V_1_2;
    }

    socket.connect(wsUrl, connectOpts).catch((err: BusinessError) => {
      if (serial !== this.connectionSerial || this.ws !== socket) {
        return;
      }
      this.ws = null;
      this.clearTimers();
      this.scheduleReconnect(serial, authGen, err.code, err.message);
    });
  }

  private scheduleReconnect(
    serial: number,
    authGen: number,
    statusCode: number,
    errorMessage: string
  ): void {
    if (serial !== this.connectionSerial || authGen !== this.activeAuthGen) {
      return;
    }
    const schedule: NativeRetrySchedule = BusinessNativeBridge.userEventRetryNext(
      this.retryAttempt,
      statusCode,
      errorMessage
    );
    if (!schedule.shouldRetry || schedule.terminal) {
      this.setState(EventStreamConnectionState.DISCONNECTED);
      return;
    }
    this.retryAttempt += 1;
    this.setState(EventStreamConnectionState.RECONNECTING);
    const delayMs: number = Math.max(500, schedule.delayMs);
    this.reconnectTimerId = setTimeout(() => {
      if (
        serial === this.connectionSerial &&
        authGen === this.activeAuthGen &&
        this.activeToken.length > 0
      ) {
        this.openConnection(serial, authGen, false);
      }
    }, delayMs);
  }

  private startHeartbeat(serial: number): void {
    if (this.heartbeatTimerId >= 0) {
      clearInterval(this.heartbeatTimerId);
    }
    this.heartbeatTimerId = setInterval(() => {
      if (serial !== this.connectionSerial || this.state !== EventStreamConnectionState.CONNECTED) {
        return;
      }
      if (this.lastWsActivityMs > 0 && Date.now() - this.lastWsActivityMs > HEARTBEAT_SILENCE_TIMEOUT_MS) {
        this.handleHeartbeatTimeout(serial, this.activeAuthGen);
        return;
      }
      this.sendPingFrame();
    }, HEARTBEAT_INTERVAL_MS);
  }

  private handleHeartbeatTimeout(serial: number, authGen: number): void {
    if (serial !== this.connectionSerial || authGen !== this.activeAuthGen) {
      return;
    }
    this.clearTimers();
    this.closeCurrentSocket('heartbeat_timeout');
    this.scheduleReconnect(serial, authGen, 0, 'heartbeat_timeout');
  }

  private clearProbeTimer(): void {
    if (this.probeTimerId >= 0) {
      clearTimeout(this.probeTimerId);
      this.probeTimerId = -1;
    }
  }

  private clearViewportTimer(): void {
    if (this.viewportTimerId >= 0) {
      clearTimeout(this.viewportTimerId);
      this.viewportTimerId = -1;
    }
  }

  private clearTimers(): void {
    this.clearViewportTimer();
    if (this.heartbeatTimerId >= 0) {
      clearInterval(this.heartbeatTimerId);
      this.heartbeatTimerId = -1;
    }
    if (this.reconnectTimerId >= 0) {
      clearTimeout(this.reconnectTimerId);
      this.reconnectTimerId = -1;
    }
    this.clearProbeTimer();
    this.lastWsActivityMs = 0;
  }

  private sendPingFrame(): void {
    if (this.ws === null) {
      return;
    }
    const pingMap: Record<string, string> = {};
    pingMap['type'] = 'ping';
    pingMap['manualStatus'] = this.manualStatusWire;
    this.ws.send(JSON.stringify(pingMap)).catch((err: Object) => {
      CohavoraLogger.warn('UserEventStream', 'sendPing', err);
    });
  }

  private async writePresenceWatch(socket: webSocket.WebSocket, plan: NativePresencePlanResult): Promise<void> {
    const payload: Record<string, Object> = {};
    payload['type'] = 'presence.watch';
    payload['fixedUserIDs'] = plan.fixedIds;
    payload['userIDs'] = plan.viewportIds;
    try {
      if (await socket.send(JSON.stringify(payload))) return;
    } catch (err) {
      CohavoraLogger.warn('UserEventStream', 'sendPresenceWatch', err as Object);
    }
    // The core marks a dispatched plan sent. Allow the same input to retry after failure.
    if (this.ws === socket && this.presenceHandle > 0) {
      BusinessNativeBridge.presenceOnStreamDisconnected(this.presenceHandle, this.activeAuthGen);
    }
  }

  private isSupportedSessionEventFrame(root: Record<string, Object>): boolean {
    if (root['major'] !== undefined) {
      const major: Object = root['major'];
      if (typeof major !== 'number' || !Number.isInteger(major) || major !== 1) {
        return false;
      }
    }
    if (root['minor'] !== undefined) {
      const minor: Object = root['minor'];
      if (typeof minor !== 'number' || !Number.isInteger(minor) || minor < 0 || minor > 0xffffffff) {
        return false;
      }
    }
    if (root['capabilities'] !== undefined) {
      const caps: Object = root['capabilities'];
      if (!Array.isArray(caps)) {
        return false;
      }
      const capArr: Array<Object> = caps as Array<Object>;
      for (let i: number = 0; i < capArr.length; i++) {
        const cap: Object | null | undefined = capArr[i];
        if (typeof cap !== 'string' || cap.trim().length === 0) {
          return false;
        }
      }
    }
    if (root['requiredCapabilities'] !== undefined) {
      const req: Object = root['requiredCapabilities'];
      if (!Array.isArray(req) || (req as Array<Object>).length > 0) {
        return false;
      }
    }
    return true;
  }

  private dispatchFrame(root: Record<string, Object>, serial: number, authGen: number): void {
    if (serial !== this.connectionSerial || authGen !== this.activeAuthGen) {
      return;
    }
    const frameType: string = JsonFieldReader.str(root, 'type').trim();
    if (frameType.length === 0) {
      return;
    }
    const seq: number = JsonFieldReader.num(root, 'seq', 0);
    if (seq > this.lastSeq) {
      this.lastSeq = seq;
    }
    const payload: Record<string, Object> = JsonFieldReader.obj(root, 'payload') ?? {};
    const classifiedCode: number = BusinessNativeBridge.eventStreamClassifyFrameType(frameType);

    if (classifiedCode === NativeEventStreamFrameCode.HELLO_OK) {
      const latestSeq: number = JsonFieldReader.num(payload, 'latestSeq', 0);
      const syncReset: boolean = JsonFieldReader.bool(payload, 'syncResetRequired', false);
      if (latestSeq > this.lastSeq) {
        this.lastSeq = latestSeq;
      }
      const selfRec: Record<string, Object> | null = JsonFieldReader.obj(payload, 'selfPresence');
      const presenceItems: Array<ContactPresenceEntry> = selfRec !== null
        ? [OpenMeetingJsonParsers.parseUserPresence(selfRec)]
        : [];
      const activeCallRec: Record<string, Object> | null = JsonFieldReader.obj(payload, 'activeIncomingCall');
      const activeCall: CallInviteMessage | null = activeCallRec !== null
        ? OpenMeetingJsonParsers.parseCallInviteMessage(activeCallRec)
        : null;

      const hasActiveSessions: boolean = payload['activeSessions'] !== undefined;
      const activeSessions: Array<ActiveSessionInfo> | undefined = hasActiveSessions
        ? OpenMeetingJsonParsers.parseActiveSessionArray(
            JsonFieldReader.arr(payload, 'activeSessions')
          )
        : undefined;

      this.emitEvent({
        kind: UserStreamEventKind.HELLO,
        seq: seq,
        latestSeq: latestSeq,
        syncResetRequired: syncReset,
        reason: '',
        treeVersion: 0,
        presenceItems: presenceItems,
        callInvite: activeCall,
        rawPayloadJson: (activeCall !== null && activeCallRec !== null)
          ? this.buildCallFrameJson('call.incoming', activeCallRec)
          : '',
        activeSessions: activeSessions
      });

      if (!syncReset) {
        const missed: Array<Object> = JsonFieldReader.arr(payload, 'missedEvents');
        for (let i: number = 0; i < missed.length; i++) {
          const sub: Record<string, Object> | null = JsonFieldReader.asRecord(missed[i]);
          if (
            sub !== null &&
            BusinessNativeBridge.eventStreamClassifyFrameType(JsonFieldReader.str(sub, 'type').trim()) !==
              NativeEventStreamFrameCode.HELLO_OK
          ) {
            this.dispatchFrame(sub, serial, authGen);
          }
        }
      }
      return;
    }

    if (classifiedCode === NativeEventStreamFrameCode.PONG) {
      const selfRec: Record<string, Object> | null = JsonFieldReader.obj(payload, 'selfPresence');
      if (selfRec !== null) {
        this.emitEvent({
          kind: UserStreamEventKind.PRESENCE_BATCH,
          seq: seq,
          latestSeq: this.lastSeq,
          syncResetRequired: false,
          reason: '',
          treeVersion: 0,
          presenceItems: [OpenMeetingJsonParsers.parseUserPresence(selfRec)],
          callInvite: null,
          rawPayloadJson: ''
        });
      }
      return;
    }

    if (classifiedCode === NativeEventStreamFrameCode.SESSION_DEVICES_CHANGED) {
      if (!this.isSupportedSessionEventFrame(root)) {
        return;
      }
      const rawActive: Object | undefined = payload['activeSessions'];
      if (!Array.isArray(rawActive)) {
        return;
      }
      const sessions: Array<ActiveSessionInfo> = OpenMeetingJsonParsers.parseActiveSessionArray(
        rawActive as Array<Object>
      );
      this.emitEvent({
        kind: UserStreamEventKind.SESSION_DEVICES_CHANGED,
        seq: seq,
        latestSeq: this.lastSeq,
        syncResetRequired: false,
        reason: '',
        treeVersion: 0,
        presenceItems: [],
        callInvite: null,
        rawPayloadJson: '',
        activeSessions: sessions
      });
      return;
    }

    if (classifiedCode === NativeEventStreamFrameCode.CALL_HANDLED_ELSEWHERE) {
      this.emitEvent({
        kind: UserStreamEventKind.CALL_HANDLED_ELSEWHERE,
        seq: seq,
        latestSeq: this.lastSeq,
        syncResetRequired: false,
        reason: '',
        treeVersion: 0,
        presenceItems: [],
        callInvite: null,
        rawPayloadJson: '',
        handledCallId: JsonFieldReader.str(payload, 'callID'),
        handledAction: JsonFieldReader.str(payload, 'action'),
        handledSessionId: JsonFieldReader.str(payload, 'handledSessionID')
      });
      return;
    }

    if (classifiedCode === NativeEventStreamFrameCode.SESSION_KICKED) {
      if (!this.isSupportedSessionEventFrame(root)) {
        return;
      }
      this.connectionSerial += 1;
      this.stop();
      this.emitEvent({
        kind: UserStreamEventKind.SESSION_KICKED,
        seq: seq,
        latestSeq: this.lastSeq,
        syncResetRequired: false,
        reason: JsonFieldReader.str(payload, 'reason', 'session_kicked'),
        treeVersion: 0,
        presenceItems: [],
        callInvite: null,
        rawPayloadJson: ''
      });
      return;
    }

    if (classifiedCode === NativeEventStreamFrameCode.PRESENCE_CHANGED_BATCH) {
      const itemsRaw: Array<Object> = JsonFieldReader.arr(payload, 'items');
      const items: Array<ContactPresenceEntry> = [];
      for (let i: number = 0; i < itemsRaw.length; i++) {
        const rec: Record<string, Object> | null = JsonFieldReader.asRecord(itemsRaw[i]);
        if (rec !== null) {
          items.push(OpenMeetingJsonParsers.parseUserPresence(rec));
        }
      }
      this.emitEvent({
        kind: UserStreamEventKind.PRESENCE_BATCH,
        seq: seq,
        latestSeq: this.lastSeq,
        syncResetRequired: false,
        reason: '',
        treeVersion: 0,
        presenceItems: items,
        callInvite: null,
        rawPayloadJson: ''
      });
      return;
    }

    if (
      classifiedCode === NativeEventStreamFrameCode.CALL_INCOMING ||
      classifiedCode === NativeEventStreamFrameCode.CALL_ACCEPTED ||
      classifiedCode === NativeEventStreamFrameCode.CALL_REJECTED ||
      classifiedCode === NativeEventStreamFrameCode.CALL_CANCELLED ||
      classifiedCode === NativeEventStreamFrameCode.CALL_TIMEOUT
    ) {
      const sessRec: Record<string, Object> | null = JsonFieldReader.obj(payload, 'session');
      let kind: UserStreamEventKind = UserStreamEventKind.CALL_INCOMING;
      if (classifiedCode === NativeEventStreamFrameCode.CALL_ACCEPTED) {
        kind = UserStreamEventKind.CALL_ACCEPTED;
        const ackCallId: string = (
          JsonFieldReader.str(payload, 'callID') ||
          (sessRec !== null ? JsonFieldReader.str(sessRec, 'callID') : '')
        ).trim();
        if (ackCallId.length > 0 && this.ws !== null) {
          const ackFrame: Record<string, string> = {};
          ackFrame['type'] = 'call.accepted.ack';
          ackFrame['callID'] = ackCallId;
          this.ws.send(JSON.stringify(ackFrame)).catch((err: Object) => {
            CohavoraLogger.warn('UserEventStream', 'sendCallAcceptedAck', err);
          });
        }
      } else if (classifiedCode === NativeEventStreamFrameCode.CALL_REJECTED) {
        kind = UserStreamEventKind.CALL_REJECTED;
      } else if (classifiedCode === NativeEventStreamFrameCode.CALL_CANCELLED) {
        kind = UserStreamEventKind.CALL_CANCELLED;
      } else if (classifiedCode === NativeEventStreamFrameCode.CALL_TIMEOUT) {
        kind = UserStreamEventKind.CALL_TIMEOUT;
      }
      const callReason: string = JsonFieldReader.str(
        payload,
        'reason',
        JsonFieldReader.str(
          payload,
          'state',
          sessRec !== null ? JsonFieldReader.str(sessRec, 'reason', JsonFieldReader.str(sessRec, 'state')) : ''
        )
      );
      this.emitEvent({
        kind: kind,
        seq: seq,
        latestSeq: this.lastSeq,
        syncResetRequired: false,
        reason: callReason,
        treeVersion: 0,
        presenceItems: [],
        callInvite: OpenMeetingJsonParsers.parseCallInviteMessage(payload),
        rawPayloadJson: this.buildCallFrameJson(frameType, payload)
      });
      return;
    }

    let simpleKind: UserStreamEventKind = UserStreamEventKind.SYNC_SEQ_ADVANCED;
    let rawPayloadOut: string = '';
    if (classifiedCode === NativeEventStreamFrameCode.GUILD_JOINED) {
      simpleKind = UserStreamEventKind.GUILD_JOINED;
      rawPayloadOut = JSON.stringify(payload);
    } else if (classifiedCode === NativeEventStreamFrameCode.GUILD_LEFT) {
      simpleKind = UserStreamEventKind.GUILD_LEFT;
      rawPayloadOut = JSON.stringify(payload);
    } else if (classifiedCode === NativeEventStreamFrameCode.GUILD_STRUCTURE_UPDATED) {
      simpleKind = UserStreamEventKind.GUILD_STRUCTURE_UPDATED;
      rawPayloadOut = JSON.stringify(payload);
    } else if (classifiedCode === NativeEventStreamFrameCode.GUILD_MEMBER_ROLE_UPDATED) {
      simpleKind = UserStreamEventKind.GUILD_MEMBER_ROLE_UPDATED;
      rawPayloadOut = JSON.stringify(payload);
    } else if (classifiedCode === NativeEventStreamFrameCode.GUILD_VOICE_STATE_UPDATED) {
      simpleKind = UserStreamEventKind.GUILD_VOICE_STATE_UPDATED;
      rawPayloadOut = JSON.stringify(payload);
    } else if (classifiedCode === NativeEventStreamFrameCode.CHANNEL_MESSAGE_CREATED) {
      simpleKind = UserStreamEventKind.CHANNEL_MESSAGE_CREATED;
      rawPayloadOut = JSON.stringify(payload);
    } else if (classifiedCode === NativeEventStreamFrameCode.CHANNEL_MESSAGE_UPDATED) {
      simpleKind = UserStreamEventKind.CHANNEL_MESSAGE_UPDATED;
      rawPayloadOut = JSON.stringify(payload);
    } else if (classifiedCode === NativeEventStreamFrameCode.CHANNEL_MESSAGE_DELETED) {
      simpleKind = UserStreamEventKind.CHANNEL_MESSAGE_DELETED;
      rawPayloadOut = JSON.stringify(payload);
    } else if (classifiedCode === NativeEventStreamFrameCode.DM_MESSAGE_CREATED) {
      simpleKind = UserStreamEventKind.DM_MESSAGE_CREATED;
      rawPayloadOut = JSON.stringify(payload);
    } else if (classifiedCode === NativeEventStreamFrameCode.CONTACT_RELATION_UPDATED) {
      simpleKind = UserStreamEventKind.CONTACT_RELATION_UPDATED;
    } else if (classifiedCode === NativeEventStreamFrameCode.CONTACT_REQUEST_RECEIVED) {
      simpleKind = UserStreamEventKind.CONTACT_REQUEST_RECEIVED;
    } else if (classifiedCode === NativeEventStreamFrameCode.CONTACT_REQUEST_HANDLED) {
      simpleKind = UserStreamEventKind.CONTACT_REQUEST_HANDLED;
    } else if (classifiedCode === NativeEventStreamFrameCode.ORG_TREE_UPDATED) {
      simpleKind = UserStreamEventKind.ORG_TREE_UPDATED;
    } else if (classifiedCode === NativeEventStreamFrameCode.MEETING_INVITED) {
      simpleKind = UserStreamEventKind.MEETING_INVITED;
    }

    this.emitEvent({
      kind: simpleKind,
      seq: seq,
      latestSeq: this.lastSeq,
      syncResetRequired: false,
      reason: '',
      treeVersion: JsonFieldReader.num(payload, 'treeVersion', 0),
      presenceItems: [],
      callInvite: null,
      rawPayloadJson: rawPayloadOut
    });
  }

  private buildCallFrameJson(frameType: string, payloadObj: Record<string, Object>): string {
    const out: Record<string, Object> = {};
    const keys: Array<string> = Object.keys(payloadObj);
    for (let i: number = 0; i < keys.length; i++) {
      const k: string = keys[i];
      out[k] = payloadObj[k];
    }
    out['type'] = frameType;
    return JSON.stringify(out);
  }

  private setState(next: EventStreamConnectionState): void {
    if (this.state === next) {
      return;
    }
    if (this.state === EventStreamConnectionState.CONNECTED && this.presenceHandle > 0) {
      BusinessNativeBridge.presenceOnStreamDisconnected(this.presenceHandle, this.activeAuthGen);
    }
    this.state = next;
    for (let i: number = 0; i < this.stateListeners.length; i++) {
      this.stateListeners[i](next);
    }
  }

  private emitEvent(event: UserStreamEvent): void {
    for (let i: number = 0; i < this.eventListeners.length; i++) {
      this.eventListeners[i](event);
    }
  }
}
