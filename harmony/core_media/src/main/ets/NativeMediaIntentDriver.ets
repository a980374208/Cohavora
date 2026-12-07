// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  BusinessNativeBridge,
  NativeMediaIntentInput,
  NativeMediaIntentResult
} from 'core_kernel';
import { MediaIntentAction, MediaIntentOutcome } from 'core_model';

/**
 * Fail-fast media intent policy evaluator backed exclusively by C11 cohavora_business_c.
 */
export class NativeMediaIntentDriver {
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
