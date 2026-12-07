// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { JSON } from '@kit.ArkTS';
import {
  BusinessNativeBridge,
  NativeCallInviteSnapshot,
  NativeMeetingCatalogResult,
  NativePresenceWatchResult
} from 'core_kernel';

/**
 * Fail-fast C11 CallInviteCoordinator bridge backed solely by libcohavora_ohos_napi.so.
 */
export class CallInviteCoordinatorBridge {
  private handle: number;

  constructor(selfUserId: string) {
    this.handle = BusinessNativeBridge.callInviteCreate(selfUserId);
  }

  public reduceJson(eventJson: string, nowMs: number = Date.now()): NativeCallInviteSnapshot {
    return BusinessNativeBridge.callInviteReduceJson(this.handle, eventJson, nowMs);
  }

  public reduceObject(event: Object, nowMs: number = Date.now()): NativeCallInviteSnapshot {
    return this.reduceJson(JSON.stringify(event), nowMs);
  }

  public close(): void {
    if (this.handle > 0) {
      const h: number = this.handle;
      this.handle = 0;
      BusinessNativeBridge.callInviteDestroy(h);
    }
  }
}

/**
 * Fail-fast C11 MeetingCatalogCoordinator bridge backed solely by libcohavora_ohos_napi.so.
 */
export class MeetingCatalogCoordinatorBridge {
  private handle: number;

  constructor() {
    this.handle = BusinessNativeBridge.meetingCatalogCreate();
  }

  public applyJson(payloadJson: string): NativeMeetingCatalogResult {
    return BusinessNativeBridge.meetingCatalogApplyJson(this.handle, payloadJson);
  }

  public close(): void {
    if (this.handle > 0) {
      const h: number = this.handle;
      this.handle = 0;
      BusinessNativeBridge.meetingCatalogDestroy(h);
    }
  }
}

/**
 * Fail-fast C11 PresenceWatchCoordinator bridge backed solely by libcohavora_ohos_napi.so.
 */
export class PresenceWatchCoordinatorBridge {
  private handle: number;

  constructor() {
    this.handle = BusinessNativeBridge.presenceWatchCreate();
  }

  public applyJson(payloadJson: string): NativePresenceWatchResult {
    return BusinessNativeBridge.presenceWatchApplyJson(this.handle, payloadJson);
  }

  public close(): void {
    if (this.handle > 0) {
      const h: number = this.handle;
      this.handle = 0;
      BusinessNativeBridge.presenceWatchDestroy(h);
    }
  }
}
