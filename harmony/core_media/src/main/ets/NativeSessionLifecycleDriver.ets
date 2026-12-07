// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  BusinessNativeBridge,
  KernelNetworkPathKind,
  NativeSessionPolicy,
  NativeSessionStateSnapshot
} from 'core_kernel';
import {
  SessionLifecycleEventType,
  SessionLifecyclePhase,
  SessionLifecyclePolicy,
  SessionLifecycleSnapshot,
  createDefaultSessionPolicy
} from 'core_model';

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
