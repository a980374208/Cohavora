// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  BusinessNativeBridge,
  KernelNetworkPathKind,
  NativeSessionPolicy,
  NativeSessionStartConfig,
  NativeSessionStateSnapshot,
  RawNapiSessionTransitionResult
} from 'core_kernel';
import {
  SessionLifecycleEventType,
  SessionLifecyclePhase,
  SessionLifecyclePolicy,
  SessionLifecycleSnapshot,
  createDefaultSessionPolicy
} from 'core_model';

export const LIFECYCLE_TRACK_AUDIO: number = 0;
export const LIFECYCLE_TRACK_VIDEO: number = 1;

export const TRACK_STARTUP_SKIPPED: number = 0;
export const TRACK_STARTUP_PENDING: number = 1;
export const TRACK_STARTUP_READY: number = 2;
export const TRACK_STARTUP_PERMISSION_DENIED: number = 3;
export const TRACK_STARTUP_FAILED: number = 4;
export const TRACK_STARTUP_CANCELLED: number = 5;

export const STARTUP_MODE_BATCH_ALL_OR_NOTHING: number = 0;
export const STARTUP_MODE_PER_TRACK_INDEPENDENT: number = 1;

export const TRACK_REQ_NOT_REQUESTED: number = 0;
export const TRACK_REQ_OPTIONAL: number = 1;
export const TRACK_REQ_REQUIRED: number = 2;

export interface SessionLifecycleTransitionSummary {
  accepted: boolean;
  actions: number;
  phase: number;
  startupOutcome: number;
  audioState: number;
  videoState: number;
  roomPresentable: boolean;
  startupCommitted: boolean;
  startupTerminal: boolean;
  listenOnly: boolean;
  reconnectPending: boolean;
  operationalReady: boolean;
  allowAutoResumeMediaAfterReconnect: boolean;
  staleEventCount: number;
}

/**
 * Fail-fast driver backing meeting session lifecycle transitions in cohavora_business_c.
 */
export class NativeSessionLifecycleDriver {
  private handle: number;

  constructor(policy: SessionLifecyclePolicy = createDefaultSessionPolicy()) {
    const nativePolicy: NativeSessionPolicy = {
      reconnectMaxAttempts: policy.reconnectMaxAttempts,
      reconnectBaseDelayMs: policy.reconnectBaseDelayMs,
      reconnectMaxDelayMs: policy.reconnectMaxDelayMs,
      connectTimeoutMs: policy.connectTimeoutMs
    };
    this.handle = BusinessNativeBridge.sessionLifecycleCreate(nativePolicy);
  }

  public reset(): void {
    if (this.handle > 0) {
      BusinessNativeBridge.sessionLifecycleReset(this.handle);
    }
  }

  public beginSession(config: NativeSessionStartConfig): SessionLifecycleTransitionSummary {
    const res: RawNapiSessionTransitionResult = BusinessNativeBridge.sessionLifecycleBeginConfig(this.handle, config);
    return this.mapTransition(res);
  }

  public onRoomConnected(sessionGeneration: number, nativeRoomGeneration: number): SessionLifecycleTransitionSummary {
    const res: RawNapiSessionTransitionResult = BusinessNativeBridge.sessionLifecycleOnRoomConnected(
      this.handle,
      sessionGeneration,
      nativeRoomGeneration
    );
    return this.mapTransition(res);
  }

  public onConnectFailed(sessionGeneration: number): SessionLifecycleTransitionSummary {
    const res: RawNapiSessionTransitionResult = BusinessNativeBridge.sessionLifecycleOnConnectFailed(
      this.handle,
      sessionGeneration
    );
    return this.mapTransition(res);
  }

  public onBatchMediaPublished(sessionGeneration: number, nativeRoomGeneration: number = 0): SessionLifecycleTransitionSummary {
    const res: RawNapiSessionTransitionResult = BusinessNativeBridge.sessionLifecycleOnBatchMediaPublished(
      this.handle,
      sessionGeneration,
      nativeRoomGeneration
    );
    return this.mapTransition(res);
  }

  public onBatchMediaFailed(sessionGeneration: number, nativeRoomGeneration: number = 0): SessionLifecycleTransitionSummary {
    const res: RawNapiSessionTransitionResult = BusinessNativeBridge.sessionLifecycleOnBatchMediaFailed(
      this.handle,
      sessionGeneration,
      nativeRoomGeneration
    );
    return this.mapTransition(res);
  }

  public onTrackStartupResult(
    sessionGeneration: number,
    trackKind: number,
    state: number,
    fatalEncryptionError: boolean = false
  ): SessionLifecycleTransitionSummary {
    const res: RawNapiSessionTransitionResult = BusinessNativeBridge.sessionLifecycleOnTrackStartupResult(
      this.handle,
      sessionGeneration,
      trackKind,
      state,
      fatalEncryptionError
    );
    return this.mapTransition(res);
  }

  public onReconnecting(sessionGeneration: number): SessionLifecycleTransitionSummary {
    const res: RawNapiSessionTransitionResult = BusinessNativeBridge.sessionLifecycleOnReconnecting(
      this.handle,
      sessionGeneration
    );
    return this.mapTransition(res);
  }

  public onReconnected(sessionGeneration: number, nativeRoomGeneration: number): SessionLifecycleTransitionSummary {
    const res: RawNapiSessionTransitionResult = BusinessNativeBridge.sessionLifecycleOnReconnected(
      this.handle,
      sessionGeneration,
      nativeRoomGeneration
    );
    return this.mapTransition(res);
  }

  public onCancelOrLeave(sessionGeneration: number): SessionLifecycleTransitionSummary {
    const res: RawNapiSessionTransitionResult = BusinessNativeBridge.sessionLifecycleOnCancelOrLeave(
      this.handle,
      sessionGeneration
    );
    return this.mapTransition(res);
  }

  public onDisconnected(sessionGeneration: number): SessionLifecycleTransitionSummary {
    const res: RawNapiSessionTransitionResult = BusinessNativeBridge.sessionLifecycleOnDisconnected(
      this.handle,
      sessionGeneration
    );
    return this.mapTransition(res);
  }

  public completeTeardown(sessionGeneration: number): SessionLifecycleTransitionSummary {
    const res: RawNapiSessionTransitionResult = BusinessNativeBridge.sessionLifecycleCompleteTeardown(
      this.handle,
      sessionGeneration
    );
    return this.mapTransition(res);
  }

  public dispatch(
    eventType: SessionLifecycleEventType,
    errorCode: number = 0,
    errorMessage: string = '',
    networkPathKind: KernelNetworkPathKind = KernelNetworkPathKind.NONE
  ): SessionLifecycleSnapshot {
    const raw: NativeSessionStateSnapshot = BusinessNativeBridge.sessionLifecycleDispatch(
      this.handle,
      eventType,
      errorCode,
      errorMessage,
      networkPathKind
    );
    return this.mapSnapshot(raw);
  }

  public getState(): SessionLifecycleSnapshot {
    const raw: NativeSessionStateSnapshot = BusinessNativeBridge.sessionLifecycleGetState(this.handle);
    return this.mapSnapshot(raw);
  }

  public close(): void {
    if (this.handle > 0) {
      const h: number = this.handle;
      this.handle = 0;
      BusinessNativeBridge.sessionLifecycleDestroy(h);
    }
  }

  private mapTransition(res: RawNapiSessionTransitionResult): SessionLifecycleTransitionSummary {
    if (res.status !== 0) throw new Error('Session lifecycle transition failed');
    const snap = res.snapshot;
    return {
      accepted: res.accepted,
      actions: res.actions,
      phase: snap.phase,
      startupOutcome: snap.startupOutcome,
      audioState: snap.audioState,
      videoState: snap.videoState,
      roomPresentable: snap.roomPresentable,
      startupCommitted: snap.startupCommitted,
      startupTerminal: snap.startupTerminal,
      listenOnly: snap.listenOnly,
      reconnectPending: snap.reconnectPending,
      operationalReady: snap.operationalReady,
      allowAutoResumeMediaAfterReconnect: snap.allowAutoResumeMediaAfterReconnect,
      staleEventCount: snap.staleEventCount
    };
  }

  private mapSnapshot(raw: NativeSessionStateSnapshot): SessionLifecycleSnapshot {
    return {
      phase: raw.phase as SessionLifecyclePhase,
      attempt: raw.attempt,
      lastErrorCode: raw.lastErrorCode,
      lastErrorMessage: raw.lastErrorMessage,
      canPublishMedia: raw.canPublishMedia,
      canReconnect: raw.canReconnect,
      nextBackoffMs: raw.nextBackoffMs,
      generation: raw.generation,
      networkPathKind: raw.networkPathKind
    };
  }
}
