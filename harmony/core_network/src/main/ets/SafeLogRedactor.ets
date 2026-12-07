// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessNativeBridge } from 'core_kernel';

/**
 * Safe log and diagnostics redactor ensuring tokens, passwords, URL queries,
 * E2EE keys, and SDP/ICE payloads never enter diagnostic logs.
 */
export class SafeLogRedactor {
  public static redactUrl(rawUrl: string): string {
    return BusinessNativeBridge.redactUrl(rawUrl);
  }

  public static redactText(raw: string): string {
    return BusinessNativeBridge.redactLogText(raw);
  }
}
