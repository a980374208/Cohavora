// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessNativeBridge, NativeAccountScopeInfo } from 'core_kernel';

/**
 * Canonical AccountScope computed by C11 business ABI (serverKey + userId isolation).
 */
export class AccountScope {
  public readonly serverKey: string;
  public readonly userId: string;
  public readonly scopeKey: string;
  public readonly storagePrefix: string;

  private constructor(serverKey: string, userId: string, scopeKey: string, storagePrefix: string) {
    this.serverKey = serverKey;
    this.userId = userId;
    this.scopeKey = scopeKey;
    this.storagePrefix = storagePrefix;
  }

  public static create(serverBaseUrl: string, userId: string): AccountScope {
    const info: NativeAccountScopeInfo = BusinessNativeBridge.accountScopeBuild(
      serverBaseUrl,
      userId
    );
    return new AccountScope(info.serverKey, info.userId, info.scopeKey, info.storagePrefix);
  }
}
