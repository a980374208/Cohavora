// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export enum SessionLifecyclePhase {
  IDLE = 0,
  PREJOIN = 1,
  CONNECTING = 2,
  IN_MEETING = 3,
  RECONNECTING = 4,
  FAILED = 5,
  ENDED = 6
}

export enum SessionLifecycleEventType {
  ENTER_PREJOIN = 0,
  START_CONNECT = 1,
  CONNECTED = 2,
  DISCONNECTED_RECOVERABLE = 3,
  DISCONNECTED_FATAL = 4,
  RETRY_TICK = 5,
  NETWORK_CHANGED = 6,
  LEAVE = 7,
  RESET = 8
}

export interface SessionLifecyclePolicy {
  reconnectMaxAttempts: number;
  reconnectBaseDelayMs: number;
  reconnectMaxDelayMs: number;
  connectTimeoutMs: number;
}

export interface SessionLifecycleSnapshot {
  phase: SessionLifecyclePhase;
  attempt: number;
  lastErrorCode: number;
  lastErrorMessage: string;
  canPublishMedia: boolean;
  canReconnect: boolean;
  nextBackoffMs: number;
  generation: number;
  networkPathKind: number;
}

export function createDefaultSessionPolicy(): SessionLifecyclePolicy {
  return {
    reconnectMaxAttempts: 5,
    reconnectBaseDelayMs: 1000,
    reconnectMaxDelayMs: 15000,
    connectTimeoutMs: 12000
  };
}
