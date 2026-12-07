// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { webSocket } from '@kit.NetworkKit';
import { BusinessError, deviceInfo } from '@kit.BasicServicesKit';
import { JSON, util } from '@kit.ArkTS';
import { BusinessNativeBridge, NativeRetrySchedule } from 'core_kernel';
import {
  CallInviteMessage,
  ContactPresenceEntry,
  UserPresenceStatus
} from 'core_model';
import { OpenMeetingEndpoints } from './OpenMeetingEndpoints';
import { JsonFieldReader, OpenMeetingJsonParsers } from './OpenMeetingJsonParsers';

export enum EventStreamConnectionState {
  DISCONNECTED = 'disconnected',
  CONNECTING = 'connecting',
  CONNECTED = 'connected',
  RECONNECTING = 'reconnecting'
}

export enum UserStreamEventKind {
  HELLO = 'hello',
  SYNC_SEQ_ADVANCED = 'sync_seq_advanced',
  SESSION_KICKED = 'session_kicked',
  SESSION_AUTH_REJECTED = 'session_auth_rejected',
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
  CALL_TIMEOUT = 'call_timeout'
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
}

export type UserStreamEventListener = (event: UserStreamEvent) => void;
export type EventStreamStateListener = (state: EventStreamConnectionState) => void;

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
  private fixedWatchIds: Array<string> = [];
  private viewportWatchIds: Array<string> = [];

  private eventListeners: Array<UserStreamEventListener> = [];
  private stateListeners: Array<EventStreamStateListener> = [];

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
      }).catch(() => {
        this.handleProbeFailure(serial, authGen, targetWs);
      });
    } catch (_err) {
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
        currentWs.close({ code: 1000, reason: reason }).catch(() => {});
      } catch (_) {
        // Ignore socket already closed.
      }
    }
  }

  public start(baseUrl: string, token: string, sinceSeq: number, authGen: number): void {
    this.stop();
    this.activeBaseUrl = baseUrl;
    this.activeToken = token;
    this.lastSeq = Math.max(0, sinceSeq);
    this.activeAuthGen = authGen;
    this.retryAttempt = 0;
    this.connectionSerial += 1;
    this.openConnection(this.connectionSerial, authGen, true);
  }

  public stop(): void {
    this.connectionSerial += 1;
    this.clearTimers();
    this.closeCurrentSocket('client_stop');
    this.activeToken = '';
    this.fixedWatchIds = [];
    this.viewportWatchIds = [];
    this.setState(EventStreamConnectionState.DISCONNECTED);
  }

  public setManualPresenceStatus(status: UserPresenceStatus): void {
    this.manualStatusWire = status === UserPresenceStatus.BUSY ? 'away' : 'online';
    if (this.state === EventStreamConnectionState.CONNECTED) {
      this.sendPingFrame();
    }
  }

  public sendPresenceWatch(fixedUserIds: Array<string>, viewportUserIds: Array<string>): void {
    this.fixedWatchIds = fixedUserIds.slice();
    this.viewportWatchIds = viewportUserIds.slice();
    if (this.state !== EventStreamConnectionState.CONNECTED || this.ws === null) {
      return;
    }
    this.writePresenceWatch(this.ws);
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
      this.setState(EventStreamConnectionState.CONNECTED);
      if (this.fixedWatchIds.length > 0 || this.viewportWatchIds.length > 0) {
        this.writePresenceWatch(socket);
      }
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
      if (err.code === 401 || err.code === 403) {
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

  private clearTimers(): void {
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
    this.ws.send(JSON.stringify(pingMap)).catch(() => {});
  }

  private writePresenceWatch(socket: webSocket.WebSocket): void {
    const payload: Record<string, Object> = {};
    payload['type'] = 'presence.watch';
    payload['fixedUserIDs'] = this.fixedWatchIds;
    payload['userIDs'] = this.viewportWatchIds;
    socket.send(JSON.stringify(payload)).catch(() => {});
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

    if (frameType === 'hello_ok') {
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

      this.emitEvent({
        kind: UserStreamEventKind.HELLO,
        seq: seq,
        latestSeq: latestSeq,
        syncResetRequired: syncReset,
        reason: '',
        treeVersion: 0,
        presenceItems: presenceItems,
        callInvite: activeCall,
        rawPayloadJson: activeCall !== null ? JSON.stringify(payload) : ''
      });

      if (!syncReset) {
        const missed: Array<Object> = JsonFieldReader.arr(payload, 'missedEvents');
        for (let i: number = 0; i < missed.length; i++) {
          const sub: Record<string, Object> | null = JsonFieldReader.asRecord(missed[i]);
          if (sub !== null && JsonFieldReader.str(sub, 'type') !== 'hello_ok') {
            this.dispatchFrame(sub, serial, authGen);
          }
        }
      }
      return;
    }

    if (frameType === 'pong') {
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

    if (frameType === 'session.kicked') {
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

    if (frameType === 'presence.changed_batch') {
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
      frameType === 'call.incoming' ||
      frameType === 'call.accepted' ||
      frameType === 'call.rejected' ||
      frameType === 'call.cancelled' ||
      frameType === 'call.timeout'
    ) {
      let kind: UserStreamEventKind = UserStreamEventKind.CALL_INCOMING;
      if (frameType === 'call.accepted') {
        kind = UserStreamEventKind.CALL_ACCEPTED;
      } else if (frameType === 'call.rejected') {
        kind = UserStreamEventKind.CALL_REJECTED;
      } else if (frameType === 'call.cancelled') {
        kind = UserStreamEventKind.CALL_CANCELLED;
      } else if (frameType === 'call.timeout') {
        kind = UserStreamEventKind.CALL_TIMEOUT;
      }
      this.emitEvent({
        kind: kind,
        seq: seq,
        latestSeq: this.lastSeq,
        syncResetRequired: false,
        reason: JsonFieldReader.str(payload, 'reason'),
        treeVersion: 0,
        presenceItems: [],
        callInvite: OpenMeetingJsonParsers.parseCallInviteMessage(payload),
        rawPayloadJson: JSON.stringify(payload)
      });
      return;
    }

    let simpleKind: UserStreamEventKind = UserStreamEventKind.SYNC_SEQ_ADVANCED;
    if (frameType === 'contact.relation_updated') {
      simpleKind = UserStreamEventKind.CONTACT_RELATION_UPDATED;
    } else if (frameType === 'contact.request_received') {
      simpleKind = UserStreamEventKind.CONTACT_REQUEST_RECEIVED;
    } else if (frameType === 'contact.request_handled') {
      simpleKind = UserStreamEventKind.CONTACT_REQUEST_HANDLED;
    } else if (frameType === 'org.tree_updated') {
      simpleKind = UserStreamEventKind.ORG_TREE_UPDATED;
    } else if (frameType === 'meeting.invited') {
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
      rawPayloadJson: ''
    });
  }

  private setState(next: EventStreamConnectionState): void {
    if (this.state === next) {
      return;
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
