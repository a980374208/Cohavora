// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessNativeBridge, NativeAuthHeaderEntry } from 'core_kernel';

export enum CredentialRejection {
  NONE = 'none',
  EXPIRED = 'expired',
  INVALID = 'invalid',
  REPLACED = 'replaced'
}

export enum CredentialRejectionV2 {
  NONE = 0,
  RECOVERABLE_ACCESS_EXPIRED = 1,
  TERMINAL_DUPLICATED_LOGIN = 2,
  TERMINAL_PASSWORD_CHANGED = 3,
  TERMINAL_ACCOUNT_DISABLED = 4,
  TERMINAL_SESSION_REVOKED = 5,
  TERMINAL_REFRESH_EXPIRED = 6,
  TRANSIENT_BACKEND_UNAVAILABLE = 7
}

export enum SessionRecoveryAction {
  IGNORE = 0,
  SILENT_REFRESH_REPLAY = 1,
  KEEP_SESSION_BACKOFF = 2,
  FORCE_LOGOUT = 3
}

export class AuthRequestPolicy {
  public static buildRequestHeaders(
    token: string,
    operationId: string,
    userAgent: string = 'Cohavora-OHOS/1.0'
  ): Record<string, string> {
    const nativeEntries: Array<NativeAuthHeaderEntry> =
      BusinessNativeBridge.authPolicyBuildHeaders(token, operationId, userAgent);
    const headers: Record<string, string> = {};
    headers['Content-Type'] = 'application/json';
    for (let i: number = 0; i < nativeEntries.length; i++) {
      const entry: NativeAuthHeaderEntry = nativeEntries[i];
      if (entry.name.length > 0 && entry.value.length > 0) {
        headers[entry.name] = entry.value;
      }
    }
    return headers;
  }

  private static mapNativeRejection(code: number): CredentialRejection {
    if (code === 1) {
      return CredentialRejection.EXPIRED;
    }
    if (code === 2) {
      return CredentialRejection.INVALID;
    }
    if (code === 3) {
      return CredentialRejection.REPLACED;
    }
    return CredentialRejection.NONE;
  }

  public static classifyRejection(_httpStatus: number, errCode: number, _errMsg: string): CredentialRejection {
    if (errCode > 0) {
      return AuthRequestPolicy.mapNativeRejection(
        BusinessNativeBridge.authClassifyCredentialRejection(errCode)
      );
    }
    return CredentialRejection.NONE;
  }

  public static classifyRejectionV2(
    httpStatus: number,
    businessCode: number,
    reason: string = ''
  ): CredentialRejectionV2 {
    const raw: number = BusinessNativeBridge.authClassifyRejectionV2(httpStatus, businessCode, reason);
    if (raw >= 0 && raw <= 7) {
      return raw as CredentialRejectionV2;
    }
    return CredentialRejectionV2.NONE;
  }

  public static canReplayAfterRefresh(path: string): boolean {
    const qIdx: number = path.indexOf('?');
    const rawPath: string = qIdx >= 0 ? path.substring(0, qIdx) : path;
    const trimmed: string = rawPath.trim();
    const normalized: string = trimmed.startsWith('/') ? trimmed : `/${trimmed}`;
    return BusinessNativeBridge.authCanReplayAfterRefresh(normalized);
  }

  public static nextProactiveRefreshDelayMs(
    clientNowMs: number,
    serverClockOffsetMs: number,
    accessIssuedAtMs: number,
    accessExpiresAtMs: number,
    jitterPermille: number
  ): number {
    return BusinessNativeBridge.authNextProactiveRefreshDelayMs(
      clientNowMs,
      serverClockOffsetMs,
      accessIssuedAtMs,
      accessExpiresAtMs,
      jitterPermille
    );
  }

  public static decideRecoveryAction(
    rejectionV2: CredentialRejectionV2,
    refreshTransportFailed: boolean,
    hasRefreshToken: boolean
  ): SessionRecoveryAction {
    const raw: number = BusinessNativeBridge.authDecideRecoveryAction(
      rejectionV2 as number,
      refreshTransportFailed,
      hasRefreshToken
    );
    if (raw >= 0 && raw <= 3) {
      return raw as SessionRecoveryAction;
    }
    return SessionRecoveryAction.KEEP_SESSION_BACKOFF;
  }

  public static canRetryIdempotent(path: string): boolean {
    const qIdx: number = path.indexOf('?');
    const rawPath: string = qIdx >= 0 ? path.substring(0, qIdx) : path;
    const trimmed: string = rawPath.trim();
    const normalized: string = trimmed.startsWith('/') ? trimmed : `/${trimmed}`;
    return BusinessNativeBridge.authCanRetryWithoutResponse(normalized);
  }
}
