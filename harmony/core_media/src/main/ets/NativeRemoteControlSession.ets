// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  BusinessNativeBridge,
  NativeControlInputEvent,
  NativeRemoteControlGrant
} from 'core_kernel';
import {
  ControlInputEvent,
  ControlInputType,
  RemoteControlPhase,
  RemoteControlRole,
  RemoteControlSessionState,
  createIdleRemoteControlState
} from 'core_model';

/**
 * Native C11 remote-control authorization & wire input event codec session.
 */
export class NativeRemoteControlSession {
  private handle: number;
  private state: RemoteControlSessionState = createIdleRemoteControlState();

  constructor(roomHandle: number) {
    this.handle = BusinessNativeBridge.remoteControlCreate(roomHandle);
  }

  public applyGrant(
    granted: boolean,
    controllerIdentity: string,
    controllerName: string,
    targetIdentity: string,
    localIdentity: string,
    expiresAtMs: number,
    allowAnnotation: boolean
  ): RemoteControlSessionState {
    const nativeGrant: NativeRemoteControlGrant = {
      granted: granted,
      controllerIdentity: controllerIdentity,
      targetIdentity: targetIdentity,
      expiresAtMs: expiresAtMs,
      allowAnnotation: allowAnnotation
    };
    BusinessNativeBridge.remoteControlSetGrant(this.handle, nativeGrant);
    const verified: NativeRemoteControlGrant = BusinessNativeBridge.remoteControlGetGrant(this.handle);

    let role: RemoteControlRole = RemoteControlRole.NONE;
    if (verified.granted) {
      if (verified.controllerIdentity === localIdentity) {
        role = RemoteControlRole.VIEWER_CONTROLLER;
      } else if (verified.targetIdentity === localIdentity) {
        role = RemoteControlRole.HOST_SHARER;
      }
    }

    this.state = {
      phase: verified.granted ? RemoteControlPhase.ACTIVE : RemoteControlPhase.REVOKED,
      role: role,
      controllerIdentity: verified.controllerIdentity,
      controllerName: controllerName,
      targetIdentity: verified.targetIdentity,
      allowAnnotation: verified.allowAnnotation,
      expiresAtMs: verified.expiresAtMs
    };
    return this.state;
  }

  public currentState(): RemoteControlSessionState {
    return this.state;
  }

  public encodeInput(event: ControlInputEvent): ArrayBuffer {
    const wire: NativeControlInputEvent = {
      eventType: event.eventType,
      normalizedX: event.normalizedX,
      normalizedY: event.normalizedY,
      deltaX: event.deltaX,
      deltaY: event.deltaY,
      keyCode: event.keyCode,
      text: event.text,
      timestampMs: event.timestampMs
    };
    return BusinessNativeBridge.remoteControlEncodeInputEvent(wire);
  }

  public decodeInput(payload: ArrayBuffer): ControlInputEvent {
    const raw: NativeControlInputEvent = BusinessNativeBridge.remoteControlDecodeInputEvent(payload);
    return {
      eventType: raw.eventType as ControlInputType,
      normalizedX: raw.normalizedX,
      normalizedY: raw.normalizedY,
      deltaX: raw.deltaX,
      deltaY: raw.deltaY,
      keyCode: raw.keyCode,
      text: raw.text,
      timestampMs: raw.timestampMs
    };
  }

  public close(): void {
    if (this.handle > 0) {
      const h: number = this.handle;
      this.handle = 0;
      BusinessNativeBridge.remoteControlDestroy(h);
    }
  }
}
