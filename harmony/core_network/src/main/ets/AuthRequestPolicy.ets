// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessNativeBridge, NativeAuthHeaderEntry } from 'core_kernel';

export enum CredentialRejection {
  NONE = 'none',
  EXPIRED = 'expired',
  INVALID = 'invalid',
  REPLACED = 'replaced'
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

  public static canRetryIdempotent(path: string): boolean {
    const qIdx: number = path.indexOf('?');
    const rawPath: string = qIdx >= 0 ? path.substring(0, qIdx) : path;
    const trimmed: string = rawPath.trim();
    const normalized: string = trimmed.startsWith('/') ? trimmed : `/${trimmed}`;
    return BusinessNativeBridge.authCanRetryWithoutResponse(normalized);
  }
}
