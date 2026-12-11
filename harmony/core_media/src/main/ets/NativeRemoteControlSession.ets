// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  BusinessNativeBridge,
  CohavoraLogger,
  KernelNativeBridge,
  NativeRcCapabilities,
  NativeRcInput,
  NativeRcMessage,
  NativeRcPeer,
  NativeRcProjection,
  NativeRcRuntimeCallbacks,
  NativeRemoteControlGrant
} from 'core_kernel';
import {
  ControlInputEvent,
  RemoteControlPhase,
  RemoteControlRole,
  RemoteControlSessionState,
  createIdleRemoteControlState
} from 'core_model';
import { CoreMediaStrings } from './CoreMediaStrings';

const RC_LOG_TAG: string = 'NativeRemoteControl';

export const TOPIC_REMOTE_CONTROL_V2: string = 'cohavora.remote-control.v2';
export const RC_MAX_WIRE_BYTES: number = 2048;

const RC_CAP_AVAILABLE: number = 0;
const RC_CAP_UNSUPPORTED_PLATFORM: number = 1;
const RC_KEYS_UNAVAILABLE: number = 0;
const RC_KEYS_POINTER_ONLY: number = 3;

const RC_STATE_IDLE: number = 0;
const RC_STATE_REQUESTING: number = 1;
const RC_STATE_CONTROLLING: number = 4;
const RC_STATE_AWAITING_ACTIVATION: number = 6;

const RC_REASON_CANCELLED: number = 2;

const RC_INPUT_MOVE: number = 0;
const RC_INPUT_BUTTON: number = 1;
const RC_INPUT_WHEEL: number = 2;
const RC_INPUT_KEY: number = 3;

const RC_TICK_INTERVAL_MS: number = 100;
const RC_SOFT_BACKPRESSURE_BYTES: number = 16 * 1024;

export interface RemoteControlPeerStamp {
  generation: number;
  incarnation: number;
}

export interface RemoteControlSessionCallbacks {
  sendPacket?: (peerIdentity: string, wire: ArrayBuffer) => boolean;
  peerStamp?: (peerIdentity: string) => RemoteControlPeerStamp | null;
  displayName?: (peerIdentity: string) => string;
  isViewVisible?: () => boolean;
  onStateChanged?: (state: RemoteControlSessionState, notice: string | null) => void;
  isSoftBackpressure?: () => boolean;
  clockMs?: () => number;
  idGenerator?: () => string;
}

function clampNormToCoord(norm: number): number {
  const clamped: number = Math.max(0, Math.min(1, norm));
  return Math.max(0, Math.min(65535, Math.round(clamped * 65535)));
}

function toArrayBufferCopy(bytes: Uint8Array): ArrayBuffer {
  const copy: Uint8Array = new Uint8Array(bytes.byteLength);
  copy.set(bytes);
  return copy.buffer;
}

export function mapRemoteControlReasonNotice(reason: number, hosting: boolean): string | null {
  switch (reason) {
    case 0:
      return null;
    case 1:
      return CoreMediaStrings.rcReasonDeclined();
    case 2:
      return CoreMediaStrings.rcReasonEnded();
    case 3:
      return CoreMediaStrings.rcReasonTimedOut();
    case 4:
      if (hosting) {
        return CoreMediaStrings.rcReasonHostUnsupported();
      }
      return CoreMediaStrings.rcReasonSingleWindowUnavailable();
    case 5:
      return CoreMediaStrings.rcReasonSourceOrPeerChanged();
    case 6:
      return CoreMediaStrings.rcReasonPeerStoppedInput();
    case 7:
      return CoreMediaStrings.rcReasonSignalingInterrupted();
    case 8:
      return CoreMediaStrings.rcReasonProtocolError();
    case 9:
      return CoreMediaStrings.rcReasonPeerBusy();
    default:
      return CoreMediaStrings.rcReasonUnavailable();
  }
}

/**
 * HarmonyOS thin adapter over C++ cohavora.remote-control.v2 runtime & 120Hz ControllerInputShaper.
 * The C++ runtime owns all protocol state, timers, rate limits, and Fail-Closed invariants.
 */
export class NativeRemoteControlSession {
  private readonly roomHandle: number;
  private readonly callbacks: RemoteControlSessionCallbacks;
  private handle: number = 0;
  private shaperHandle: number = 0;
  private selectedPeer: string | null = null;
  private selectedTrack: string | null = null;
  private grant: string = '';
  private inputEpoch: number = 0;
  private inputPaused: boolean = true;
  private latestProjection: NativeRcProjection | null = null;
  private state: RemoteControlSessionState = createIdleRemoteControlState();
  private statusNotice: string = '';
  private tickTimerId: number = -1;
  private idCounter: number = 0;

  constructor(roomHandle: number, callbacks?: RemoteControlSessionCallbacks) {
    this.roomHandle = roomHandle;
    this.callbacks = callbacks !== undefined ? callbacks : {};
    this.ensureHandles();
  }

  private nowMs(): number {
    if (this.callbacks.clockMs !== undefined) {
      return this.callbacks.clockMs();
    }
    return BusinessNativeBridge.rcNowMs();
  }

  private nextRequestId(): string {
    if (this.callbacks.idGenerator !== undefined) {
      return this.callbacks.idGenerator();
    }
    this.idCounter += 1;
    return `rc-ohos-${Date.now()}-${this.idCounter}`;
  }

  private resolveDisplayName(peerIdentity: string): string {
    if (this.callbacks.displayName !== undefined) {
      return this.callbacks.displayName(peerIdentity);
    }
    return peerIdentity;
  }

  private isViewVisibleNow(): boolean {
    if (this.callbacks.isViewVisible !== undefined) {
      return this.callbacks.isViewVisible();
    }
    return true;
  }

  private checkSoftBackpressure(): boolean {
    if (this.callbacks.isSoftBackpressure !== undefined) {
      return this.callbacks.isSoftBackpressure();
    }
    if (this.roomHandle <= 0) {
      return false;
    }
    try {
      return KernelNativeBridge.roomGetReliableBufferedAmount(this.roomHandle) > RC_SOFT_BACKPRESSURE_BYTES;
    } catch (err) {
      CohavoraLogger.debug(RC_LOG_TAG, 'checkSoftBackpressure', CohavoraLogger.formatSafeError(err as Object));
      return false;
    }
  }

  private sendWirePacket(peerIdentity: string, wire: Uint8Array): boolean {
    const buf: ArrayBuffer = toArrayBufferCopy(wire);
    if (this.callbacks.sendPacket !== undefined) {
      return this.callbacks.sendPacket(peerIdentity, buf);
    }
    if (this.roomHandle <= 0 || peerIdentity.length === 0) {
      return false;
    }
    try {
      KernelNativeBridge.roomPublishDataPacket(
        this.roomHandle,
        TOPIC_REMOTE_CONTROL_V2,
        buf,
        true,
        [peerIdentity]
      );
      return true;
    } catch (err) {
      CohavoraLogger.warn(RC_LOG_TAG, 'sendWirePacket', err as Object);
      return false;
    }
  }

  private isPeerCurrent(peerIdentity: string, generation: number, incarnation: number): boolean {
    if (this.callbacks.peerStamp !== undefined) {
      const stamp: RemoteControlPeerStamp | null = this.callbacks.peerStamp(peerIdentity);
      return stamp !== null && stamp.generation === generation && stamp.incarnation === incarnation;
    }
    return generation > 0 && incarnation > 0;
  }

  private ensureHandles(): void {
    if (this.handle <= 0) {
      const runtimeCallbacks: NativeRcRuntimeCallbacks = {
        sendWire: (peerIdentity: string, wire: Uint8Array): boolean => {
          return this.sendWirePacket(peerIdentity, wire);
        },
        peerCurrent: (peerIdentity: string, generation: number, incarnation: number): boolean => {
          return this.isPeerCurrent(peerIdentity, generation, incarnation);
        },
        newId: (): string => {
          return this.nextRequestId();
        },
        queryCapabilities: (): NativeRcCapabilities => {
          return {
            controllerStatus: RC_CAP_AVAILABLE,
            hostStatus: RC_CAP_UNSUPPORTED_PLATFORM,
            controllerKeys: RC_KEYS_POINTER_ONLY
          };
        },
        onProjection: (proj: NativeRcProjection): void => {
          this.handleProjection(proj);
        }
      };
      this.handle = BusinessNativeBridge.remoteControlCreate(this.roomHandle, runtimeCallbacks);
    }
    if (this.shaperHandle <= 0) {
      this.shaperHandle = BusinessNativeBridge.rcInputShaperCreate();
    }
  }

  private handleProjection(proj: NativeRcProjection): void {
    const prevState: number = this.latestProjection !== null ? this.latestProjection.state : RC_STATE_IDLE;
    const prevEpoch: number = this.inputEpoch;

    let mappedPhase: RemoteControlPhase = RemoteControlPhase.IDLE;
    let role: RemoteControlRole = RemoteControlRole.NONE;
    if (proj.state === RC_STATE_REQUESTING) {
      mappedPhase = RemoteControlPhase.REQUESTING;
    } else if (proj.state === RC_STATE_AWAITING_ACTIVATION) {
      mappedPhase = RemoteControlPhase.PENDING_APPROVAL;
    } else if (proj.state === RC_STATE_CONTROLLING) {
      mappedPhase = RemoteControlPhase.ACTIVE;
    }
    if (mappedPhase !== RemoteControlPhase.IDLE) {
      role = proj.hosting ? RemoteControlRole.HOST_SHARER : RemoteControlRole.VIEWER_CONTROLLER;
    }

    const notice: string | null = mapRemoteControlReasonNotice(proj.reason, proj.hosting);
    this.statusNotice = notice !== null ? notice : '';

    if (
      this.shaperHandle > 0 &&
      (proj.state !== RC_STATE_CONTROLLING ||
        proj.inputPaused ||
        proj.state !== prevState ||
        proj.inputEpoch !== prevEpoch)
    ) {
      BusinessNativeBridge.rcInputShaperReset(this.shaperHandle);
    }

    this.latestProjection = proj;
    this.grant = mappedPhase !== RemoteControlPhase.IDLE ? proj.grant : '';
    this.inputEpoch = mappedPhase !== RemoteControlPhase.IDLE ? proj.inputEpoch : 0;
    this.inputPaused = proj.inputPaused;

    const controllerId: string = mappedPhase !== RemoteControlPhase.IDLE && !proj.hosting ? proj.peer : '';
    const targetId: string = mappedPhase !== RemoteControlPhase.IDLE ? proj.peer : '';
    this.state = {
      phase: mappedPhase,
      role: role,
      controllerIdentity: controllerId,
      controllerName: mappedPhase !== RemoteControlPhase.IDLE ? this.resolveDisplayName(proj.peer) : '',
      targetIdentity: targetId,
      allowAnnotation: false,
      expiresAtMs: 0
    };

    if (mappedPhase === RemoteControlPhase.IDLE) {
      this.stopTickTimer();
    } else {
      this.startTickTimer();
    }

    if (this.callbacks.onStateChanged !== undefined) {
      this.callbacks.onStateChanged(this.state, notice);
    }
  }

  private startTickTimer(): void {
    if (this.tickTimerId >= 0) {
      return;
    }
    this.tickTimerId = setInterval((): void => {
      this.tick();
    }, RC_TICK_INTERVAL_MS);
  }

  private stopTickTimer(): void {
    if (this.tickTimerId >= 0) {
      clearInterval(this.tickTimerId);
      this.tickTimerId = -1;
    }
  }

  public isActive(): boolean {
    return this.state.phase !== RemoteControlPhase.IDLE;
  }

  public canSendInput(): boolean {
    return this.state.phase === RemoteControlPhase.ACTIVE && !this.inputPaused && this.inputEpoch > 0;
  }

  public currentState(): RemoteControlSessionState {
    return this.state;
  }

  public currentStatusNotice(): string {
    return this.statusNotice;
  }

  public currentProjection(): NativeRcProjection | null {
    return this.latestProjection;
  }

  private dispatchShaperBatch(batch: Array<NativeRcInput>, nowMs: number): void {
    if (this.handle <= 0 || batch.length === 0) {
      return;
    }
    for (let i: number = 0; i < batch.length; i++) {
      if (!this.canSendInput()) {
        break;
      }
      BusinessNativeBridge.rcRuntimeInput(
        this.handle,
        batch[i],
        this.grant,
        nowMs,
        this.inputEpoch
      );
    }
  }

  private offerShapedInput(input: NativeRcInput, nowMs: number): void {
    if (!this.canSendInput() || this.handle <= 0 || this.shaperHandle <= 0) {
      return;
    }
    const batch: Array<NativeRcInput> = BusinessNativeBridge.rcInputShaperOffer(
      this.shaperHandle,
      input,
      nowMs,
      this.checkSoftBackpressure()
    );
    this.dispatchShaperBatch(batch, nowMs);
  }

  private flushShaper(nowMs: number, resetAfter: boolean): void {
    if (this.handle > 0 && this.shaperHandle > 0 && this.canSendInput()) {
      const batch: Array<NativeRcInput> = BusinessNativeBridge.rcInputShaperFlush(
        this.shaperHandle,
        nowMs,
        this.checkSoftBackpressure()
      );
      this.dispatchShaperBatch(batch, nowMs);
    }
    if (resetAfter && this.shaperHandle > 0) {
      BusinessNativeBridge.rcInputShaperReset(this.shaperHandle);
    }
  }

  public requestControl(peerIdentity: string, _peerDisplayName: string, trackSid: string): boolean {
    if (!this.isViewVisibleNow() || this.selectedPeer !== peerIdentity || this.selectedTrack !== trackSid) {
      return false;
    }
    if (this.callbacks.peerStamp === undefined) {
      return false;
    }
    const stamp: RemoteControlPeerStamp | null = this.callbacks.peerStamp(peerIdentity);
    if (stamp === null || stamp.generation <= 0 || stamp.incarnation <= 0) {
      return false;
    }
    this.ensureHandles();
    const peer: NativeRcPeer = {
      identity: peerIdentity,
      generation: stamp.generation,
      incarnation: stamp.incarnation
    };
    BusinessNativeBridge.rcRuntimeRequest(this.handle, peer, trackSid, this.nowMs());
    return this.isActive();
  }

  public onRemoteControlPacket(senderIdentity: string, payload: ArrayBuffer): void {
    if (payload.byteLength === 0 || payload.byteLength > RC_MAX_WIRE_BYTES) {
      return;
    }
    const msg: NativeRcMessage | null = BusinessNativeBridge.rcDecodeWireMessage(payload);
    if (msg === null) {
      return;
    }
    let gen: number = 1;
    let inc: number = 1;
    if (this.callbacks.peerStamp !== undefined) {
      const stamp: RemoteControlPeerStamp | null = this.callbacks.peerStamp(senderIdentity);
      if (stamp === null || stamp.generation <= 0 || stamp.incarnation <= 0) {
        return;
      }
      gen = stamp.generation;
      inc = stamp.incarnation;
    }
    this.ensureHandles();
    const peer: NativeRcPeer = {
      identity: senderIdentity,
      generation: gen,
      incarnation: inc
    };
    BusinessNativeBridge.rcRuntimeReceive(this.handle, msg, peer, this.nowMs());
    if (this.state.phase === RemoteControlPhase.PENDING_APPROVAL) {
      this.onVisibilityChanged();
    }
  }

  public receive(senderIdentity: string, payload: ArrayBuffer): void {
    this.onRemoteControlPacket(senderIdentity, payload);
  }

  public onVisibilityChanged(): void {
    if (this.handle <= 0 || !this.isActive()) {
      return;
    }
    const visible: boolean = this.isViewVisibleNow();
    const nowMs: number = this.nowMs();
    if (visible && this.state.phase === RemoteControlPhase.PENDING_APPROVAL) {
      BusinessNativeBridge.rcRuntimeActivate(this.handle, this.grant, nowMs);
    } else if (this.state.phase === RemoteControlPhase.ACTIVE) {
      if (!visible && !this.inputPaused) {
        this.flushShaper(nowMs, true);
      }
      BusinessNativeBridge.rcRuntimePause(this.handle, !visible, this.grant, nowMs);
    }
  }

  public setViewVisible(visible: boolean): void {
    if (this.handle <= 0 || !this.isActive()) {
      return;
    }
    const nowMs: number = this.nowMs();
    if (visible && this.state.phase === RemoteControlPhase.PENDING_APPROVAL) {
      BusinessNativeBridge.rcRuntimeActivate(this.handle, this.grant, nowMs);
    } else if (this.state.phase === RemoteControlPhase.ACTIVE) {
      if (!visible && !this.inputPaused) {
        this.flushShaper(nowMs, true);
      }
      BusinessNativeBridge.rcRuntimePause(this.handle, !visible, this.grant, nowMs);
    }
  }

  public sendMove(nx: number, ny: number): boolean {
    if (!this.canSendInput() || !this.isViewVisibleNow() || !Number.isFinite(nx) || !Number.isFinite(ny)) {
      return false;
    }
    this.ensureHandles();
    this.offerShapedInput({
      kind: RC_INPUT_MOVE,
      x: clampNormToCoord(nx),
      y: clampNormToCoord(ny),
      code: 0,
      down: false,
      extended: false
    }, this.nowMs());
    return this.canSendInput();
  }

  public sendButton(nx: number, ny: number, button: number, down: boolean): boolean {
    if (!this.canSendInput() || !this.isViewVisibleNow() || !Number.isFinite(nx) || !Number.isFinite(ny) ||
      button < 1 || button > 3) {
      return false;
    }
    this.ensureHandles();
    const nowMs: number = this.nowMs();
    const px: number = clampNormToCoord(nx);
    const py: number = clampNormToCoord(ny);
    this.offerShapedInput({
      kind: RC_INPUT_MOVE,
      x: px,
      y: py,
      code: 0,
      down: false,
      extended: false
    }, nowMs);
    this.offerShapedInput({
      kind: RC_INPUT_BUTTON,
      x: px,
      y: py,
      code: button,
      down: down,
      extended: false
    }, nowMs);
    return this.canSendInput();
  }

  public sendTap(nx: number, ny: number, button: number = 1): boolean {
    if (!this.canSendInput() || !this.isViewVisibleNow() || !Number.isFinite(nx) || !Number.isFinite(ny) ||
      button < 1 || button > 3) {
      return false;
    }
    this.ensureHandles();
    const nowMs: number = this.nowMs();
    const px: number = clampNormToCoord(nx);
    const py: number = clampNormToCoord(ny);
    this.offerShapedInput({
      kind: RC_INPUT_MOVE,
      x: px,
      y: py,
      code: 0,
      down: false,
      extended: false
    }, nowMs);
    this.offerShapedInput({
      kind: RC_INPUT_BUTTON,
      x: px,
      y: py,
      code: button,
      down: true,
      extended: false
    }, nowMs);
    this.offerShapedInput({
      kind: RC_INPUT_BUTTON,
      x: px,
      y: py,
      code: button,
      down: false,
      extended: false
    }, nowMs);
    return this.canSendInput();
  }

  public sendScroll(nx: number, ny: number, delta: number): boolean {
    if (!this.canSendInput() || !this.isViewVisibleNow() || !Number.isFinite(nx) || !Number.isFinite(ny) ||
      delta === 0) {
      return false;
    }
    this.ensureHandles();
    this.offerShapedInput({
      kind: RC_INPUT_WHEEL,
      x: clampNormToCoord(nx),
      y: clampNormToCoord(ny),
      code: Math.round(delta),
      down: false,
      extended: false
    }, this.nowMs());
    return this.canSendInput();
  }

  public sendKey(code: number, down: boolean, extended: boolean = false): boolean {
    if (!this.canSendInput() || !this.isViewVisibleNow() || code === 0) {
      return false;
    }
    this.ensureHandles();
    this.offerShapedInput({
      kind: RC_INPUT_KEY,
      x: 0,
      y: 0,
      code: code,
      down: down,
      extended: extended
    }, this.nowMs());
    return this.canSendInput();
  }

  public onRemoteShareTrackChanged(activePeerIdentity: string | null, activeTrackSid: string | null): void {
    this.selectedPeer = activePeerIdentity;
    this.selectedTrack = activeTrackSid;
    if (this.isActive() && (this.state.targetIdentity !== activePeerIdentity ||
      (this.latestProjection !== null && this.latestProjection.track !== activeTrackSid))) {
      this.stop(CoreMediaStrings.rcShareSourceChanged());
    }
  }

  public tick(): void {
    if (this.handle <= 0 || !this.isActive()) {
      this.stopTickTimer();
      return;
    }
    this.onVisibilityChanged();
    if (!this.isActive()) {
      return;
    }
    const nowMs: number = this.nowMs();
    this.flushShaper(nowMs, false);
    if (this.isActive()) {
      BusinessNativeBridge.rcRuntimeTick(this.handle, nowMs);
    }
  }

  public stop(notice?: string | null): void {
    if (this.handle <= 0 || !this.isActive()) {
      this.stopTickTimer();
      return;
    }
    this.flushShaper(this.nowMs(), true);
    if (this.isActive()) {
      BusinessNativeBridge.rcRuntimeStop(this.handle, RC_REASON_CANCELLED);
    }
    this.stopTickTimer();
    if (notice !== undefined && notice !== null) {
      this.statusNotice = notice;
      if (this.callbacks.onStateChanged !== undefined) {
        this.callbacks.onStateChanged(this.state, notice);
      }
    }
  }

  /** Legacy compatibility helper retained for incremental shell migration (W3B-OH). */
  public applyGrant(
    granted: boolean,
    _controllerIdentity: string,
    _controllerName: string,
    _targetIdentity: string,
    _localIdentity: string,
    _expiresAtMs: number,
    _allowAnnotation: boolean
  ): RemoteControlSessionState {
    if (!granted) {
      this.stop(null);
    }
    return this.state;
  }

  /** Legacy helper retained for binary encode tests; v2 control sends via rcRuntimeInput. */
  public encodeInput(event: ControlInputEvent): ArrayBuffer {
    const evtCopy: ControlInputEvent = {
      eventType: event.eventType,
      normalizedX: event.normalizedX,
      normalizedY: event.normalizedY,
      deltaX: event.deltaX,
      deltaY: event.deltaY,
      keyCode: event.keyCode,
      text: event.text,
      timestampMs: event.timestampMs
    };
    return BusinessNativeBridge.remoteControlEncodeInputEvent({
      eventType: evtCopy.eventType,
      normalizedX: evtCopy.normalizedX,
      normalizedY: evtCopy.normalizedY,
      deltaX: evtCopy.deltaX,
      deltaY: evtCopy.deltaY,
      keyCode: evtCopy.keyCode,
      text: evtCopy.text,
      timestampMs: evtCopy.timestampMs
    });
  }

  public close(): void {
    this.stopTickTimer();
    if (this.shaperHandle > 0) {
      const sh: number = this.shaperHandle;
      this.shaperHandle = 0;
      BusinessNativeBridge.rcInputShaperDestroy(sh);
    }
    if (this.handle > 0) {
      const h: number = this.handle;
      this.handle = 0;
      BusinessNativeBridge.remoteControlDestroy(h);
    }
    this.selectedPeer = null;
    this.selectedTrack = null;
    this.grant = '';
    this.inputEpoch = 0;
    this.inputPaused = true;
    this.latestProjection = null;
    this.statusNotice = '';
    this.state = createIdleRemoteControlState();
  }
}
