// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  BusinessNativeBridge,
  NativeMediaIntentInput,
  NativeMediaIntentResult,
  NativeMediaIntentSnapshot,
  NativeMediaIntentSnapshotV2,
  NativeMediaIntentTransitionResult
} from 'core_kernel';
import { MediaIntentAction, MediaIntentOutcome } from 'core_model';

export const MEDIA_INTERRUPT_NONE: number = 0;
export const MEDIA_INTERRUPT_SYSTEM_SUSPEND: number = 1 << 0;
export const MEDIA_INTERRUPT_SCREEN_LOCK: number = 1 << 1;
export const MEDIA_INTERRUPT_APP_BACKGROUND: number = 1 << 2;
export const MEDIA_INTERRUPT_AUDIO_FOCUS_TRANSIENT: number = 1 << 3;
export const MEDIA_INTERRUPT_AUDIO_FOCUS_PERMANENT: number = 1 << 4;
export const MEDIA_INTERRUPT_SYSTEM_CALL: number = 1 << 5;
export const MEDIA_INTERRUPT_CAMERA_UNAVAILABLE: number = 1 << 6;
export const MEDIA_INTERRUPT_MIC_UNAVAILABLE: number = 1 << 7;
export const MEDIA_INTERRUPT_NETWORK_RECONNECT: number = 1 << 8;

export const MEDIA_ACTION_SUSPEND_MIC: number = 1 << 0;
export const MEDIA_ACTION_RESUME_MIC: number = 1 << 1;
export const MEDIA_ACTION_SUSPEND_CAM: number = 1 << 2;
export const MEDIA_ACTION_RESUME_CAM: number = 1 << 3;
export const MEDIA_ACTION_PAUSE_SHARE: number = 1 << 5;
export const MEDIA_ACTION_RESUME_SHARE: number = 1 << 6;

export const RECONNECT_POLICY_PRESERVE_INTENT: number = 0;
export const RECONNECT_POLICY_MUTE_ON_RECONNECT: number = 1;

export enum MediaPrepState {
  NOT_STARTED = 0,
  SKIPPED_BY_INTENT = 1,
  ATTEMPTED = 2
}

/**
 * Stateful & fail-fast media intent arbitration coordinator backed exclusively by C11 cohavora_business_c.
 */
export class NativeMediaIntentDriver {
  private handle: number;

  constructor() {
    this.handle = BusinessNativeBridge.mediaIntentCreateHandle();
  }

  public reset(): void {
    if (this.handle > 0) {
      BusinessNativeBridge.mediaIntentResetHandle(this.handle);
    }
  }

  public snapshot(): NativeMediaIntentSnapshot {
    return BusinessNativeBridge.mediaIntentSnapshotGet(this.handle);
  }

  public snapshotV2(): NativeMediaIntentSnapshotV2 {
    return BusinessNativeBridge.mediaIntentSnapshotGetV2(this.handle);
  }

  public markPrepState(
    sessionGeneration: bigint, isVideo: boolean, state: MediaPrepState
  ): NativeMediaIntentTransitionResult {
    return BusinessNativeBridge.mediaIntentMarkPrepState(this.handle, sessionGeneration, isVideo, state);
  }

  public onMuteApplied(
    sessionGeneration: bigint, isVideo: boolean, revision: bigint
  ): NativeMediaIntentTransitionResult {
    return BusinessNativeBridge.mediaIntentOnMuteApplied(this.handle, sessionGeneration, isVideo, revision);
  }

  public beginSession(
    sessionGeneration: number | bigint,
    reconnectPolicy: number,
    micDesired: boolean,
    camDesired: boolean,
    preferredCameraId: string = ''
  ): NativeMediaIntentTransitionResult {
    return BusinessNativeBridge.mediaIntentBeginSession(
      this.handle,
      sessionGeneration,
      reconnectPolicy,
      micDesired,
      camDesired,
      preferredCameraId
    );
  }

  public setUserMicDesired(sessionGeneration: number, desired: boolean): NativeMediaIntentTransitionResult {
    return BusinessNativeBridge.mediaIntentSetUserMicDesired(this.handle, sessionGeneration, desired);
  }

  public setUserCamDesired(
    sessionGeneration: number,
    desired: boolean,
    preferredCameraId: string = ''
  ): NativeMediaIntentTransitionResult {
    return BusinessNativeBridge.mediaIntentSetUserCamDesired(
      this.handle,
      sessionGeneration,
      desired,
      preferredCameraId.length > 0,
      preferredCameraId
    );
  }

  public onPermissionDenied(sessionGeneration: number, isVideo: boolean): NativeMediaIntentTransitionResult {
    return BusinessNativeBridge.mediaIntentOnPermissionDenied(this.handle, sessionGeneration, isVideo);
  }

  public onSystemInterrupt(
    sessionGeneration: number,
    reasons: number,
    pauseShare: boolean = false
  ): NativeMediaIntentTransitionResult {
    return BusinessNativeBridge.mediaIntentOnSystemInterrupt(this.handle, sessionGeneration, reasons, pauseShare);
  }

  public onSystemResume(sessionGeneration: number, reasons: number): NativeMediaIntentTransitionResult {
    return BusinessNativeBridge.mediaIntentOnSystemResume(this.handle, sessionGeneration, reasons);
  }

  public onShareStarted(sessionGeneration: number, qualityCode: number = 0): NativeMediaIntentTransitionResult {
    return BusinessNativeBridge.mediaIntentOnShareStarted(this.handle, sessionGeneration, qualityCode);
  }

  public onShareStopped(sessionGeneration: number): NativeMediaIntentTransitionResult {
    return BusinessNativeBridge.mediaIntentOnShareStopped(this.handle, sessionGeneration);
  }

  public setUserSharePaused(sessionGeneration: number, paused: boolean): NativeMediaIntentTransitionResult {
    return BusinessNativeBridge.mediaIntentSetUserSharePaused(this.handle, sessionGeneration, paused);
  }

  public onReconnectStarted(sessionGeneration: number): NativeMediaIntentTransitionResult {
    return BusinessNativeBridge.mediaIntentOnReconnectStarted(this.handle, sessionGeneration);
  }

  public onReconnectCompleted(sessionGeneration: number): NativeMediaIntentTransitionResult {
    return BusinessNativeBridge.mediaIntentOnReconnectCompleted(this.handle, sessionGeneration);
  }

  public endSession(sessionGeneration: number): NativeMediaIntentTransitionResult {
    return BusinessNativeBridge.mediaIntentEndSession(this.handle, sessionGeneration);
  }

  public close(): void {
    if (this.handle > 0) {
      const h: number = this.handle;
      this.handle = 0;
      BusinessNativeBridge.mediaIntentDestroyHandle(h);
    }
  }

  public static evaluate(
    action: MediaIntentAction,
    requestedValue: boolean,
    permissionGranted: boolean,
    hasHardwareDevice: boolean,
    roomConnected: boolean,
    activeShareOwnerId: string,
    localIdentity: string
  ): MediaIntentOutcome {
    const input: NativeMediaIntentInput = {
      action: action,
      requestedValue: requestedValue,
      permissionGranted: permissionGranted,
      hasHardwareDevice: hasHardwareDevice,
      roomConnected: roomConnected,
      activeShareOwnerId: activeShareOwnerId,
      localIdentity: localIdentity
    };
    const res: NativeMediaIntentResult = BusinessNativeBridge.mediaIntentEvaluate(input);
    return {
      allowed: res.allowed,
      effectiveValue: res.effectiveValue,
      reasonCode: res.reasonCode,
      reasonMessage: res.reasonMessage,
      requiresPermissionPrompt: res.requiresPermissionPrompt
    };
  }
}
