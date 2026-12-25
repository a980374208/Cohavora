// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { BusinessError, deviceInfo } from '@kit.BasicServicesKit';
import { asset } from '@kit.AssetStoreKit';
import { huks } from '@kit.UniversalKeystoreKit';
import { cryptoFramework } from '@kit.CryptoArchitectureKit';
import { preferences } from '@kit.ArkData';
import { common } from '@kit.AbilityKit';
import { JSON, util } from '@kit.ArkTS';
import { AuthSession } from 'core_model';
import { CohavoraLogger } from 'core_kernel';
import { AccountScope } from './AccountScope';

const CREDENTIAL_PREFS_NAME: string = 'cohavora_wrapped_credentials';
const ACTIVE_SCOPE_KEY: string = 'active_account_scope';
const KEY_REMEMBER_ACCOUNT: string = 'pref_remember_account';
const KEY_AUTO_LOGIN: string = 'pref_auto_login';
const KEY_LAST_ACCOUNT: string = 'pref_last_account';
const KEY_BIOMETRIC_PROTECTED: string = 'pref_biometric_protected';
const KEY_LOCKED_BY_USER: string = 'pref_locked_by_user';
const ENROLL_DISMISSED_PREFIX: string = 'pref_bio_enroll_dismissed_';
const META_SID_PREFIX: string = 'meta_sid_';
const META_TVER_PREFIX: string = 'meta_tver_';
const KEY_DEVICE_ID: string = 'pref_device_id';
const HUKS_KEY_ALIAS: string = 'cohavora_credential_aes256_gcm_v1';
const HUKS_BIO_KEY_ALIAS: string = 'cohavora_credential_bio_aes256_gcm_v2';
const HUKS_ERR_ALREADY_EXISTS: number = 12000017;
const ASSET_ALIAS_PREFIX: string = 'cohavora.session.';
const ASSET_ERR_SERVICE_UNAVAILABLE: number = 24000001;
const ASSET_ERR_NOT_FOUND: number = 24000002;
const ASSET_ERR_DUPLICATED: number = 24000003;
const ASSET_ERR_ACCESS_DENIED: number = 24000004;
const ASSET_ERR_UNSUPPORTED: number = 24000017;
const ASSET_MAX_SECRET_BYTES: number = 1024;
const ASSET_CHUNK_PREFIX: string = 'cohavora_asset_chunks_2:';
const ASSET_CHUNK_MAX_COUNT: number = 8;
const MAX_ERROR_DETAIL_LEN: number = 240;

export interface LoginPrefs {
  rememberAccount: boolean;
  autoLogin: boolean;
  lastAccount: string;
}

/**
 * Credential store using @kit.AssetStoreKit as primary hardware-backed store,
 * with @kit.UniversalKeystoreKit (HUKS AES-256-GCM) wrapped Preferences fallback
 * for emulator environments without Asset service availability.
 */
export class CredentialStore {
  private static readonly sharedEncoder: util.TextEncoder = new util.TextEncoder('utf-8');
  private static readonly sharedBase64: util.Base64Helper = new util.Base64Helper();
  private readonly prefs: preferences.Preferences;
  private readonly encoder: util.TextEncoder = CredentialStore.sharedEncoder;
  private readonly decoder: util.TextDecoder = util.TextDecoder.create('utf-8');

  constructor(context: common.Context) {
    const opts: preferences.Options = { name: CREDENTIAL_PREFS_NAME };
    this.prefs = preferences.getPreferencesSync(context, opts);
  }

  public getOrCreateDeviceId(): string {
    const existing: string = String(this.prefs.getSync(KEY_DEVICE_ID, '')).trim();
    if (existing.length > 0) {
      return existing;
    }
    const created: string = util.generateRandomUUID(true);
    try {
      this.prefs.putSync(KEY_DEVICE_ID, created);
      this.prefs.flush().catch((flushErr: Object) => {
        CohavoraLogger.warn('CredentialStore', 'flushDeviceId', flushErr);
      });
    } catch (err) {
      CohavoraLogger.warn('CredentialStore', 'persistDeviceId', err as Object);
    }
    return created;
  }

  public getLoginPrefs(): LoginPrefs {
    return {
      rememberAccount: Boolean(this.prefs.getSync(KEY_REMEMBER_ACCOUNT, true)),
      autoLogin: Boolean(this.prefs.getSync(KEY_AUTO_LOGIN, true)),
      lastAccount: String(this.prefs.getSync(KEY_LAST_ACCOUNT, ''))
    };
  }

  public async saveLoginPrefs(next: LoginPrefs): Promise<void> {
    try {
      this.prefs.putSync(KEY_REMEMBER_ACCOUNT, next.rememberAccount);
      this.prefs.putSync(KEY_AUTO_LOGIN, next.autoLogin);
      this.prefs.putSync(KEY_LAST_ACCOUNT, next.rememberAccount ? next.lastAccount : '');
      await this.prefs.flush();
    } catch (err) {
      CohavoraLogger.warn('CredentialStore', 'saveLoginPrefs', err as Object);
    }
  }

  public isBiometricProtected(): boolean {
    return Boolean(this.prefs.getSync(KEY_BIOMETRIC_PROTECTED, false));
  }

  public async setBiometricProtected(enabled: boolean): Promise<void> {
    try {
      this.prefs.putSync(KEY_BIOMETRIC_PROTECTED, enabled);
      await this.prefs.flush();
    } catch (err) {
      CohavoraLogger.warn('CredentialStore', 'setBiometricProtected', err as Object);
    }
  }

  public isLockedByUser(): boolean {
    return Boolean(this.prefs.getSync(KEY_LOCKED_BY_USER, false));
  }

  public async setLockedByUser(locked: boolean): Promise<void> {
    try {
      this.prefs.putSync(KEY_LOCKED_BY_USER, locked);
      await this.prefs.flush();
    } catch (err) {
      CohavoraLogger.warn('CredentialStore', 'setLockedByUser', err as Object);
    }
  }

  public isEnrollPromptDismissed(serverBaseUrl: string, userId: string): boolean {
    const scope: AccountScope = AccountScope.create(serverBaseUrl, userId);
    return Boolean(this.prefs.getSync(`${ENROLL_DISMISSED_PREFIX}${scope.scopeKey}`, false));
  }

  public async setEnrollPromptDismissed(
    serverBaseUrl: string,
    userId: string,
    dismissed: boolean
  ): Promise<void> {
    const scope: AccountScope = AccountScope.create(serverBaseUrl, userId);
    try {
      this.prefs.putSync(`${ENROLL_DISMISSED_PREFIX}${scope.scopeKey}`, dismissed);
      await this.prefs.flush();
    } catch (err) {
      CohavoraLogger.warn('CredentialStore', 'setEnrollPromptDismissed', err as Object);
    }
  }

  public getActiveScopeKey(): string {
    return String(this.prefs.getSync(ACTIVE_SCOPE_KEY, ''));
  }

  public static formatErrorDetail(err: Object | string | undefined): string {
    if (err === undefined || err === null) {
      return 'empty error';
    }
    let detail: string = '';
    if (typeof err === 'string') {
      detail = err.trim();
    } else if (err instanceof Error) {
      const errName: string = err.name.trim();
      const errMsg: string = err.message.trim();
      if (errName.length > 0 && errMsg.length > 0) {
        detail = `${errName}: ${errMsg}`;
      } else {
        detail = errMsg.length > 0 ? errMsg : errName;
      }
    }
    if (detail.length === 0 && typeof err === 'object') {
      const bErr: BusinessError = err as BusinessError;
      const hasCode: boolean = typeof bErr.code === 'number';
      const hasMsg: boolean = typeof bErr.message === 'string' && bErr.message.trim().length > 0;
      if (hasCode && hasMsg) {
        detail = `code=${bErr.code} ${bErr.message.trim()}`;
      } else if (hasCode) {
        detail = `code=${bErr.code}`;
      } else if (hasMsg) {
        detail = bErr.message.trim();
      } else {
        try {
          const text: string = String(err);
          detail = text === '[object Object]' ? 'unstructured error object' : text.trim();
        } catch (_strErr) {
          detail = 'unstructured error object';
        }
      }
    }
    if (detail.length === 0) {
      return 'unknown error';
    }
    return detail.length > MAX_ERROR_DETAIL_LEN ? detail.slice(0, MAX_ERROR_DETAIL_LEN) : detail;
  }

  private static wrapOperationError(op: string, err: Object | string | undefined): Error {
    return new Error(`${op} failed: ${CredentialStore.formatErrorDetail(err)}`);
  }

  private static parseChunkCount(secretBytes: Uint8Array): number {
    if (secretBytes.byteLength <= ASSET_CHUNK_PREFIX.length || secretBytes.byteLength > 64) {
      return 0;
    }
    const text: string = util.TextDecoder.create('utf-8').decodeToString(secretBytes);
    if (!text.startsWith(ASSET_CHUNK_PREFIX)) {
      return 0;
    }
    const countStr: string = text.slice(ASSET_CHUNK_PREFIX.length).trim();
    if (!/^[1-9][0-9]*$/.test(countStr)) {
      return 0;
    }
    const count: number = Number(countStr);
    return count >= 1 && count <= ASSET_CHUNK_MAX_COUNT ? count : 0;
  }

  private static async writeSingleAssetSlot(
    alias: string,
    slotBytes: Uint8Array,
    requireBiometricAuth: boolean
  ): Promise<void> {
    const aliasBytes: Uint8Array = CredentialStore.sharedEncoder.encodeInto(alias);
    const attrs: asset.AssetMap = new Map<asset.Tag, asset.Value>();
    attrs.set(asset.Tag.ALIAS, aliasBytes);
    attrs.set(asset.Tag.SECRET, slotBytes);
    if (requireBiometricAuth) {
      attrs.set(asset.Tag.ACCESSIBILITY, asset.Accessibility.DEVICE_UNLOCKED);
      attrs.set(asset.Tag.REQUIRE_PASSWORD_SET, true);
      attrs.set(asset.Tag.AUTH_TYPE, asset.AuthType.ANY);
      attrs.set(asset.Tag.AUTH_VALIDITY_PERIOD, 30);
    } else {
      attrs.set(asset.Tag.ACCESSIBILITY, asset.Accessibility.DEVICE_POWERED_ON);
      attrs.set(asset.Tag.REQUIRE_PASSWORD_SET, false);
      attrs.set(asset.Tag.AUTH_TYPE, asset.AuthType.NONE);
    }
    attrs.set(asset.Tag.CONFLICT_RESOLUTION, asset.ConflictResolution.OVERWRITE);
    try {
      await asset.add(attrs);
    } catch (err) {
      const code: number = (err as BusinessError).code;
      if (code === ASSET_ERR_DUPLICATED) {
        try {
          await CredentialStore.removeSingleAssetSlot(alias);
          await asset.add(attrs);
        } catch (retryErr) {
          throw CredentialStore.wrapOperationError('asset.add', retryErr as Object);
        }
      } else {
        throw CredentialStore.wrapOperationError('asset.add', err as Object);
      }
    }
  }

  private static async removeSingleAssetSlot(alias: string): Promise<void> {
    const query: asset.AssetMap = new Map<asset.Tag, asset.Value>();
    query.set(asset.Tag.ALIAS, CredentialStore.sharedEncoder.encodeInto(alias));
    try {
      await asset.remove(query);
    } catch (err) {
      if ((err as BusinessError).code !== ASSET_ERR_NOT_FOUND) {
        throw CredentialStore.wrapOperationError('asset.remove', err as Object);
      }
    }
  }

  private static async querySingleAssetSlot(alias: string): Promise<Uint8Array | null> {
    const query: asset.AssetMap = new Map<asset.Tag, asset.Value>();
    query.set(asset.Tag.ALIAS, CredentialStore.sharedEncoder.encodeInto(alias));
    query.set(asset.Tag.RETURN_TYPE, asset.ReturnType.ALL);
    const rows: Array<asset.AssetMap> = await asset.query(query);
    const secret: asset.Value | undefined = rows.length > 0 ? rows[0].get(asset.Tag.SECRET) : undefined;
    return secret instanceof Uint8Array ? secret : null;
  }

  private static async readExistingChunkCount(alias: string): Promise<number> {
    try {
      const existing: Uint8Array | null = await CredentialStore.querySingleAssetSlot(alias);
      return existing !== null ? CredentialStore.parseChunkCount(existing) : 0;
    } catch (_err) {
      return 0;
    }
  }

  public static async readAssetBytes(alias: string): Promise<Uint8Array | null> {
    const primary: Uint8Array | null = await CredentialStore.querySingleAssetSlot(alias);
    if (primary === null) {
      return null;
    }
    const chunkCount: number = CredentialStore.parseChunkCount(primary);
    if (chunkCount <= 0) {
      return primary;
    }
    const parts: Array<Uint8Array> = [];
    let totalLen: number = 0;
    for (let i: number = 0; i < chunkCount; i++) {
      const part: Uint8Array | null = await CredentialStore.querySingleAssetSlot(`${alias}.p${i}`);
      if (part === null || part.byteLength === 0) {
        throw new Error(`asset.query missing chunk ${i}/${chunkCount}`);
      }
      parts.push(part);
      totalLen += part.byteLength;
    }
    const combined: Uint8Array = new Uint8Array(totalLen);
    let offset: number = 0;
    for (let i: number = 0; i < parts.length; i++) {
      combined.set(parts[i], offset);
      offset += parts[i].byteLength;
    }
    return combined;
  }

  public static async writeAssetBytes(
    alias: string,
    plainBytes: Uint8Array,
    requireBiometricAuth: boolean
  ): Promise<void> {
    const prevChunkCount: number = await CredentialStore.readExistingChunkCount(alias);
    if (plainBytes.byteLength <= ASSET_MAX_SECRET_BYTES) {
      await CredentialStore.writeSingleAssetSlot(alias, plainBytes, requireBiometricAuth);
      for (let i: number = 0; i < prevChunkCount; i++) {
        await CredentialStore.removeSingleAssetSlot(`${alias}.p${i}`);
      }
      return;
    }
    if (requireBiometricAuth) {
      throw new Error(`asset.add biometric payload exceeds ${ASSET_MAX_SECRET_BYTES} bytes (${plainBytes.byteLength})`);
    }
    const chunkCount: number = Math.ceil(plainBytes.byteLength / ASSET_MAX_SECRET_BYTES);
    if (chunkCount > ASSET_CHUNK_MAX_COUNT) {
      throw new Error(`asset.add payload exceeds max chunk count (${plainBytes.byteLength} bytes)`);
    }
    for (let i: number = 0; i < chunkCount; i++) {
      const start: number = i * ASSET_MAX_SECRET_BYTES;
      const end: number = Math.min(plainBytes.byteLength, start + ASSET_MAX_SECRET_BYTES);
      await CredentialStore.writeSingleAssetSlot(`${alias}.p${i}`, plainBytes.slice(start, end), false);
    }
    const manifestBytes: Uint8Array = CredentialStore.sharedEncoder.encodeInto(`${ASSET_CHUNK_PREFIX}${chunkCount}`);
    await CredentialStore.writeSingleAssetSlot(alias, manifestBytes, false);
    for (let i: number = chunkCount; i < prevChunkCount; i++) {
      await CredentialStore.removeSingleAssetSlot(`${alias}.p${i}`);
    }
  }

  public static async removeAssetBytes(alias: string): Promise<void> {
    const prevChunkCount: number = await CredentialStore.readExistingChunkCount(alias);
    for (let i: number = 0; i < prevChunkCount; i++) {
      await CredentialStore.removeSingleAssetSlot(`${alias}.p${i}`);
    }
    await CredentialStore.removeSingleAssetSlot(alias);
  }

  public static async writeSecretWithHuksFallback(
    prefs: preferences.Preferences,
    huksKeyAlias: string,
    alias: string,
    plainBytes: Uint8Array
  ): Promise<void> {
    let assetSaved: boolean = false;
    try {
      await CredentialStore.writeAssetBytes(alias, plainBytes, false);
      assetSaved = true;
    } catch (assetErr) {
      CohavoraLogger.debug(
        'CredentialStore',
        'writeAssetFallbackToHuks',
        CohavoraLogger.formatSafeError(assetErr as Object)
      );
      assetSaved = false;
    }

    if (assetSaved) {
      if (prefs.hasSync(alias)) {
        prefs.deleteSync(alias);
        await prefs.flush();
      }
      return;
    }

    const wrappedEnvelope: string = await CredentialStore.encryptBytesWithHuks(
      huksKeyAlias,
      alias,
      plainBytes
    );
    prefs.putSync(alias, wrappedEnvelope);
    await prefs.flush();
  }

  public static async readSecretWithHuksFallback(
    prefs: preferences.Preferences,
    huksKeyAlias: string,
    alias: string
  ): Promise<Uint8Array | null> {
    try {
      const secret: Uint8Array | null = await CredentialStore.readAssetBytes(alias);
      if (secret !== null) {
        return secret;
      }
    } catch (err) {
      const code: number = (err as BusinessError).code;
      if (code === ASSET_ERR_ACCESS_DENIED) {
        return null;
      }
      if (code === ASSET_ERR_NOT_FOUND && !prefs.hasSync(alias)) {
        return null;
      }
      // Fall through to HUKS-wrapped Preferences fallback if present.
    }

    if (!prefs.hasSync(alias)) {
      return null;
    }
    const rawWrapped: string = String(prefs.getSync(alias, ''));
    if (rawWrapped.length === 0) {
      return null;
    }
    try {
      return await CredentialStore.decryptBytesWithHuks(huksKeyAlias, alias, rawWrapped);
    } catch (decErr) {
      CohavoraLogger.warn('CredentialStore', 'decryptBytesWithHuks', decErr as Object);
      return null;
    }
  }

  public static async removeSecretWithFallback(
    prefs: preferences.Preferences,
    alias: string
  ): Promise<void> {
    try {
      await CredentialStore.removeAssetBytes(alias);
    } catch (rmErr) {
      CohavoraLogger.warn('CredentialStore', 'removeSecretAsset', rmErr as Object);
    }
    if (prefs.hasSync(alias)) {
      prefs.deleteSync(alias);
      await prefs.flush();
    }
  }

  private async writeAssetAsync(
    alias: string,
    plainBytes: Uint8Array,
    requireBiometricAuth: boolean
  ): Promise<void> {
    await CredentialStore.writeAssetBytes(alias, plainBytes, requireBiometricAuth);
  }

  private async removeAssetByAliasAsync(alias: string): Promise<void> {
    await CredentialStore.removeAssetBytes(alias);
  }

  public async hasSavedSessionAvailable(): Promise<boolean> {
    const activeScope: string = String(this.prefs.getSync(ACTIVE_SCOPE_KEY, ''));
    if (activeScope.trim().length === 0) {
      return false;
    }
    const alias: string = `${ASSET_ALIAS_PREFIX}${activeScope}`;
    if (this.prefs.hasSync(alias)) {
      return true;
    }
    try {
      const query: asset.AssetMap = new Map<asset.Tag, asset.Value>();
      query.set(asset.Tag.ALIAS, this.encoder.encodeInto(alias));
      query.set(asset.Tag.RETURN_TYPE, asset.ReturnType.ATTRIBUTES);
      const rows = await asset.query(query);
      return rows.length > 0;
    } catch (err) {
      CohavoraLogger.warn('CredentialStore', 'hasSavedSessionAvailable', err as Object);
      return false;
    }
  }

  public async saveSession(
    session: AuthSession,
    protectWithBiometric: boolean = this.isBiometricProtected()
  ): Promise<void> {
    const scope: AccountScope = AccountScope.create(session.serverBaseUrl, session.userId);
    const alias: string = `${ASSET_ALIAS_PREFIX}${scope.scopeKey}`;
    const metaSidKey: string = `${META_SID_PREFIX}${scope.scopeKey}`;
    const metaTverKey: string = `${META_TVER_PREFIX}${scope.scopeKey}`;
    if (session.sessionId !== undefined && session.sessionId.length > 0) {
      const prevSid: string = String(this.prefs.getSync(metaSidKey, ''));
      const prevTverRaw: preferences.ValueType = this.prefs.getSync(metaTverKey, 0);
      const prevTver: number = typeof prevTverRaw === 'number' ? prevTverRaw : Number(prevTverRaw);
      if (
        prevSid.length > 0 &&
        prevSid === session.sessionId &&
        Number.isFinite(prevTver) &&
        prevTver > (session.tokenVersion ?? 0)
      ) {
        return;
      }
      if (!this.isBiometricProtected()) {
        const existing: AuthSession | null = await this.loadSessionByScopeKey(scope.scopeKey);
        if (
          existing !== null &&
          existing.sessionId === session.sessionId &&
          (existing.tokenVersion ?? 0) > (session.tokenVersion ?? 0)
        ) {
          return;
        }
      }
    }
    const payloadObj: Record<string, Object> = {};
    payloadObj['version'] = 3;
    payloadObj['serverBaseUrl'] = session.serverBaseUrl;
    payloadObj['userId'] = session.userId;
    if (session.account !== undefined && session.account.length > 0) {
      payloadObj['account'] = session.account;
    }
    payloadObj['imToken'] = session.imToken;
    if (session.chatToken.length > 0 && session.chatToken !== session.imToken) {
      payloadObj['chatToken'] = session.chatToken;
    }
    payloadObj['nickname'] = session.nickname;
    if (session.faceUrl.length > 0) {
      payloadObj['faceUrl'] = session.faceUrl;
    }
    if (session.expiresAtMs > 0 && session.expiresAtMs !== (session.accessTokenExpiresAtMs ?? 0)) {
      payloadObj['expiresAtMs'] = session.expiresAtMs;
    }
    payloadObj['allowHttpCleartext'] = session.allowHttpCleartext;
    if (session.refreshToken !== undefined && session.refreshToken.length > 0) {
      payloadObj['refreshToken'] = session.refreshToken;
    }
    if (session.sessionId !== undefined && session.sessionId.length > 0) {
      payloadObj['sessionId'] = session.sessionId;
    }
    if (session.tokenVersion !== undefined && session.tokenVersion > 0) {
      payloadObj['tokenVersion'] = session.tokenVersion;
    }
    if (session.accessIssuedAtMs !== undefined && session.accessIssuedAtMs > 0) {
      payloadObj['accessIssuedAtMs'] = session.accessIssuedAtMs;
    }
    if (session.accessTokenExpiresAtMs !== undefined && session.accessTokenExpiresAtMs > 0) {
      payloadObj['accessTokenExpiresAtMs'] = session.accessTokenExpiresAtMs;
    }
    if (session.refreshTokenExpiresAtMs !== undefined && session.refreshTokenExpiresAtMs > 0) {
      payloadObj['refreshTokenExpiresAtMs'] = session.refreshTokenExpiresAtMs;
    }
    if (session.serverClockOffsetMs !== undefined && session.serverClockOffsetMs !== 0) {
      payloadObj['serverClockOffsetMs'] = session.serverClockOffsetMs;
    }
    const serialized: string = JSON.stringify(payloadObj);
    const plainBytes: Uint8Array = this.encoder.encodeInto(serialized);

    let assetSaved: boolean = false;
    let storedWithBiometric: boolean = false;
    let assetErrDetail: string = '';
    try {
      await this.writeAssetAsync(alias, plainBytes, protectWithBiometric);
      assetSaved = true;
      storedWithBiometric = protectWithBiometric;
    } catch (bioErr) {
      assetErrDetail = CredentialStore.formatErrorDetail(bioErr as Object);
      CohavoraLogger.warn('CredentialStore', 'saveSessionAssetFallback', bioErr as Object);
      assetSaved = false;
    }

    if (!assetSaved) {
      if (protectWithBiometric) {
        try {
          const bioWrapped: string = await CredentialStore.encryptBytesWithBiometricHuks(
            HUKS_BIO_KEY_ALIAS,
            scope.scopeKey,
            plainBytes
          );
          this.prefs.putSync(alias, bioWrapped);
          storedWithBiometric = true;
          try {
            await this.removeAssetByAliasAsync(alias);
          } catch (rmErr) {
            CohavoraLogger.warn('CredentialStore', 'cleanupAssetOnFallback', rmErr as Object);
          }
        } catch (bioWrapErr) {
          CohavoraLogger.warn('CredentialStore', 'saveSessionBioHuksFailClosed', bioWrapErr as Object);
          const curActive: string = String(this.prefs.getSync(ACTIVE_SCOPE_KEY, ''));
          const alreadyHasSaved: boolean = curActive === scope.scopeKey && (await this.hasSavedSessionAvailable());
          if (alreadyHasSaved) {
            return;
          }
          if (this.prefs.hasSync(alias)) {
            this.prefs.deleteSync(alias);
          }
          if (curActive === scope.scopeKey) {
            this.prefs.deleteSync(ACTIVE_SCOPE_KEY);
          }
          this.prefs.putSync(KEY_BIOMETRIC_PROTECTED, false);
          await this.prefs.flush();
          return;
        }
      } else {
        try {
          const wrappedEnvelope: string = await this.encryptWithHuks(scope.scopeKey, plainBytes);
          this.prefs.putSync(alias, wrappedEnvelope);
          storedWithBiometric = false;
          try {
            await this.removeAssetByAliasAsync(alias);
          } catch (rmErr) {
            CohavoraLogger.warn('CredentialStore', 'cleanupAssetOnFallback', rmErr as Object);
          }
        } catch (huksErr) {
          CohavoraLogger.warn('CredentialStore', 'saveSessionHuksError', huksErr as Object);
          throw new Error(
            `saveSession failed (asset=${assetErrDetail}; huks=${CredentialStore.formatErrorDetail(huksErr as Object)})`
          );
        }
      }
    } else if (this.prefs.hasSync(alias)) {
      this.prefs.deleteSync(alias);
    }

    if (session.sessionId !== undefined && session.sessionId.length > 0) {
      this.prefs.putSync(metaSidKey, session.sessionId);
      this.prefs.putSync(metaTverKey, session.tokenVersion ?? 0);
    }
    this.prefs.putSync(KEY_BIOMETRIC_PROTECTED, storedWithBiometric);
    this.prefs.putSync(ACTIVE_SCOPE_KEY, scope.scopeKey);
    await this.prefs.flush();
  }

  public async loadSession(serverBaseUrl: string, userId: string): Promise<AuthSession | null> {
    if (this.isBiometricProtected()) {
      return null;
    }
    const scope: AccountScope = AccountScope.create(serverBaseUrl, userId);
    return this.loadSessionByScopeKey(scope.scopeKey);
  }

  public async loadActiveSession(): Promise<AuthSession | null> {
    if (this.isBiometricProtected()) {
      return null;
    }
    const activeScope: string = String(this.prefs.getSync(ACTIVE_SCOPE_KEY, ''));
    if (activeScope.trim().length === 0) {
      return null;
    }
    return this.loadSessionByScopeKey(activeScope);
  }

  public async loadActiveSessionWithBiometric(
    authenticateWithChallenge: (challenge: Uint8Array) => Promise<Uint8Array | null>
  ): Promise<AuthSession | null> {
    const activeScope: string = String(this.prefs.getSync(ACTIVE_SCOPE_KEY, ''));
    if (activeScope.trim().length === 0 || !this.isBiometricProtected()) {
      return null;
    }
    const alias: string = `${ASSET_ALIAS_PREFIX}${activeScope}`;

    let preQueryChallenge: Uint8Array | null = null;
    let fallbackToHuks: boolean = false;
    try {
      const preQueryMap: asset.AssetMap = new Map<asset.Tag, asset.Value>();
      preQueryMap.set(asset.Tag.ALIAS, this.encoder.encodeInto(alias));
      preQueryChallenge = await asset.preQuery(preQueryMap);
    } catch (preErr) {
      const code: number = (preErr as BusinessError).code ?? 0;
      if (
        (code === ASSET_ERR_NOT_FOUND ||
          code === ASSET_ERR_SERVICE_UNAVAILABLE ||
          code === ASSET_ERR_UNSUPPORTED) &&
        this.prefs.hasSync(alias)
      ) {
        fallbackToHuks = true;
      } else {
        return null;
      }
    }

    if (!fallbackToHuks && preQueryChallenge !== null) {
      const challenge: Uint8Array = preQueryChallenge;
      try {
        const authToken: Uint8Array | null = await authenticateWithChallenge(challenge);
        if (authToken === null || authToken.byteLength === 0) {
          return null;
        }
        const queryMap: asset.AssetMap = new Map<asset.Tag, asset.Value>();
        queryMap.set(asset.Tag.ALIAS, this.encoder.encodeInto(alias));
        queryMap.set(asset.Tag.RETURN_TYPE, asset.ReturnType.ALL);
        queryMap.set(asset.Tag.AUTH_CHALLENGE, challenge);
        queryMap.set(asset.Tag.AUTH_TOKEN, authToken);
        const results: Array<asset.AssetMap> = await asset.query(queryMap);
        if (results.length > 0) {
          const secretVal: asset.Value | undefined = results[0].get(asset.Tag.SECRET);
          if (secretVal instanceof Uint8Array) {
            return this.parseAuthSession(this.decoder.decodeToString(secretVal));
          }
        }
        return null;
      } finally {
        const postMap: asset.AssetMap = new Map<asset.Tag, asset.Value>();
        postMap.set(asset.Tag.AUTH_CHALLENGE, challenge);
        try {
          await asset.postQuery(postMap);
        } catch (postErr) {
          CohavoraLogger.warn('CredentialStore', 'assetPostQuery', postErr as Object);
        }
      }
    }

    if (fallbackToHuks && this.prefs.hasSync(alias)) {
      const rawWrapped: string = String(this.prefs.getSync(alias, ''));
      if (!rawWrapped.startsWith('v2-bio:')) {
        return null;
      }
      try {
        const decrypted: Uint8Array = await CredentialStore.decryptBytesWithBiometricHuks(
          HUKS_BIO_KEY_ALIAS,
          activeScope,
          rawWrapped,
          authenticateWithChallenge
        );
        return this.parseAuthSession(this.decoder.decodeToString(decrypted));
      } catch (huksBioErr) {
        CohavoraLogger.warn('CredentialStore', 'loadBioHuksDecrypt', huksBioErr as Object);
        return null;
      }
    }
    return null;
  }

  public async clearSession(serverBaseUrl: string, userId: string): Promise<void> {
    const scope: AccountScope = AccountScope.create(serverBaseUrl, userId);
    const alias: string = `${ASSET_ALIAS_PREFIX}${scope.scopeKey}`;

    try {
      await this.removeAssetByAliasAsync(alias);
    } catch (rmErr) {
      CohavoraLogger.warn('CredentialStore', 'clearSessionAsset', rmErr as Object);
    }

    let dirty: boolean = false;
    if (this.prefs.hasSync(alias)) {
      this.prefs.deleteSync(alias);
      dirty = true;
    }
    const metaSidKey: string = `${META_SID_PREFIX}${scope.scopeKey}`;
    const metaTverKey: string = `${META_TVER_PREFIX}${scope.scopeKey}`;
    if (this.prefs.hasSync(metaSidKey)) {
      this.prefs.deleteSync(metaSidKey);
      dirty = true;
    }
    if (this.prefs.hasSync(metaTverKey)) {
      this.prefs.deleteSync(metaTverKey);
      dirty = true;
    }
    const activeScope: string = String(this.prefs.getSync(ACTIVE_SCOPE_KEY, ''));
    if (activeScope === scope.scopeKey) {
      this.prefs.deleteSync(ACTIVE_SCOPE_KEY);
      this.prefs.putSync(KEY_BIOMETRIC_PROTECTED, false);
      this.prefs.putSync(KEY_LOCKED_BY_USER, false);
      dirty = true;
    }
    if (dirty) {
      await this.prefs.flush();
    }
  }

  public async clearActiveSession(): Promise<void> {
    const activeScope: string = String(this.prefs.getSync(ACTIVE_SCOPE_KEY, ''));
    if (activeScope.trim().length > 0) {
      const alias: string = `${ASSET_ALIAS_PREFIX}${activeScope}`;
      try {
        await this.removeAssetByAliasAsync(alias);
      } catch (rmErr) {
        CohavoraLogger.warn('CredentialStore', 'clearActiveSessionAsset', rmErr as Object);
      }
      if (this.prefs.hasSync(alias)) {
        this.prefs.deleteSync(alias);
      }
      const metaSidKey: string = `${META_SID_PREFIX}${activeScope}`;
      const metaTverKey: string = `${META_TVER_PREFIX}${activeScope}`;
      if (this.prefs.hasSync(metaSidKey)) {
        this.prefs.deleteSync(metaSidKey);
      }
      if (this.prefs.hasSync(metaTverKey)) {
        this.prefs.deleteSync(metaTverKey);
      }
      this.prefs.deleteSync(ACTIVE_SCOPE_KEY);
    }
    this.prefs.putSync(KEY_BIOMETRIC_PROTECTED, false);
    this.prefs.putSync(KEY_LOCKED_BY_USER, false);
    await this.prefs.flush();
  }

  public isAccessTokenExpired(
    session: AuthSession,
    skewMs: number = 30000,
    nowMs: number = Date.now()
  ): boolean {
    const accessExpMs: number = (session.accessTokenExpiresAtMs ?? 0) > 0
      ? (session.accessTokenExpiresAtMs ?? 0)
      : session.expiresAtMs;
    if (accessExpMs <= 0) {
      return false;
    }
    const calibratedNowMs: number = nowMs + (session.serverClockOffsetMs ?? 0);
    return calibratedNowMs + Math.max(0, skewMs) >= accessExpMs;
  }

  public isSessionExpired(session: AuthSession, nowMs: number = Date.now()): boolean {
    const hasRefresh: boolean = session.refreshToken !== undefined && session.refreshToken.trim().length > 0;
    if (session.imToken.trim().length === 0 && session.chatToken.trim().length === 0 && !hasRefresh) {
      return true;
    }
    const calibratedNowMs: number = nowMs + (session.serverClockOffsetMs ?? 0);
    if (hasRefresh) {
      const refreshExpMs: number = session.refreshTokenExpiresAtMs ?? 0;
      if (refreshExpMs > 0 && calibratedNowMs >= refreshExpMs) {
        return true;
      }
      return false;
    }
    if (session.expiresAtMs > 0 && calibratedNowMs >= session.expiresAtMs) {
      return true;
    }
    return false;
  }

  private async loadSessionByScopeKey(scopeKey: string): Promise<AuthSession | null> {
    const alias: string = `${ASSET_ALIAS_PREFIX}${scopeKey}`;
    try {
      const secretVal: Uint8Array | null = await CredentialStore.readAssetBytes(alias);
      if (secretVal !== null) {
        const decodedText: string = this.decoder.decodeToString(secretVal);
        return this.parseAuthSession(decodedText);
      }
    } catch (err) {
      if ((err as BusinessError).code === ASSET_ERR_ACCESS_DENIED) {
        return null;
      }
      // Fall through to HUKS-wrapped Preferences entry if present.
    }

    if (!this.prefs.hasSync(alias)) {
      return null;
    }
    const rawWrapped: string = String(this.prefs.getSync(alias, ''));
    if (rawWrapped.length === 0) {
      return null;
    }
    try {
      const decrypted: Uint8Array = await this.decryptWithHuks(scopeKey, rawWrapped);
      const text: string = this.decoder.decodeToString(decrypted);
      return this.parseAuthSession(text);
    } catch (decErr) {
      CohavoraLogger.warn('CredentialStore', 'loadSessionDecryptHuks', decErr as Object);
      return null;
    }
  }

  private parseAuthSession(jsonText: string): AuthSession | null {
    try {
      const parsed: Object | null = JSON.parse(jsonText);
      if (parsed === null || typeof parsed !== 'object') {
        return null;
      }
      const record: Record<string, Object> = parsed as Record<string, Object>;
      if (Number(record['version'] ?? 0) !== 3) {
        return null;
      }
      const userId: string = String(record['userId'] ?? '');
      const serverBaseUrl: string = String(record['serverBaseUrl'] ?? '');
      if (userId.length === 0 || serverBaseUrl.length === 0) {
        return null;
      }
      const imToken: string = String(record['imToken'] ?? '');
      const rawChatToken: string = typeof record['chatToken'] === 'string' ? String(record['chatToken']) : '';
      const chatToken: string = rawChatToken.length > 0 ? rawChatToken : imToken;
      const accessTokenExpiresAtMs: number = typeof record['accessTokenExpiresAtMs'] === 'number'
        ? Number(record['accessTokenExpiresAtMs'])
        : Number(record['expiresAtMs'] ?? 0);
      const expiresAtMs: number = typeof record['expiresAtMs'] === 'number'
        ? Number(record['expiresAtMs'])
        : accessTokenExpiresAtMs;
      return {
        serverBaseUrl: serverBaseUrl,
        userId: userId,
        account: String(record['account'] ?? ''),
        imToken: imToken,
        chatToken: chatToken,
        nickname: String(record['nickname'] ?? ''),
        faceUrl: String(record['faceUrl'] ?? ''),
        expiresAtMs: expiresAtMs,
        allowHttpCleartext: Boolean(record['allowHttpCleartext'] ?? false),
        refreshToken: typeof record['refreshToken'] === 'string' ? String(record['refreshToken']) : '',
        sessionId: typeof record['sessionId'] === 'string' ? String(record['sessionId']) : '',
        tokenVersion: typeof record['tokenVersion'] === 'number' ? Number(record['tokenVersion']) : 0,
        accessIssuedAtMs: typeof record['accessIssuedAtMs'] === 'number' ? Number(record['accessIssuedAtMs']) : 0,
        accessTokenExpiresAtMs: accessTokenExpiresAtMs,
        refreshTokenExpiresAtMs: typeof record['refreshTokenExpiresAtMs'] === 'number'
          ? Number(record['refreshTokenExpiresAtMs'])
          : 0,
        serverClockOffsetMs: typeof record['serverClockOffsetMs'] === 'number'
          ? Number(record['serverClockOffsetMs'])
          : 0
      };
    } catch (parseErr) {
      CohavoraLogger.warn('CredentialStore', 'parseAuthSession', parseErr as Object);
      return null;
    }
  }

  public static async ensureHuksAesKey(keyAlias: string = HUKS_KEY_ALIAS): Promise<void> {
    const queryOpts: huks.HuksOptions = { properties: [] };
    let exists: boolean = false;
    try {
      exists = await huks.isKeyItemExist(keyAlias, queryOpts);
    } catch (queryErr) {
      CohavoraLogger.debug(
        'CredentialStore',
        'huksIsKeyItemExist',
        CohavoraLogger.formatSafeError(queryErr as Object)
      );
      exists = false;
    }
    if (exists) {
      return;
    }

    const genProps: Array<huks.HuksParam> = [
      { tag: huks.HuksTag.HUKS_TAG_ALGORITHM, value: huks.HuksKeyAlg.HUKS_ALG_AES },
      { tag: huks.HuksTag.HUKS_TAG_KEY_SIZE, value: huks.HuksKeySize.HUKS_AES_KEY_SIZE_256 },
      {
        tag: huks.HuksTag.HUKS_TAG_PURPOSE,
        value: huks.HuksKeyPurpose.HUKS_KEY_PURPOSE_ENCRYPT | huks.HuksKeyPurpose.HUKS_KEY_PURPOSE_DECRYPT
      },
      { tag: huks.HuksTag.HUKS_TAG_BLOCK_MODE, value: huks.HuksCipherMode.HUKS_MODE_GCM },
      { tag: huks.HuksTag.HUKS_TAG_PADDING, value: huks.HuksKeyPadding.HUKS_PADDING_NONE }
    ];
    const genOpts: huks.HuksOptions = { properties: genProps };
    try {
      await huks.generateKeyItem(keyAlias, genOpts);
    } catch (genErr) {
      if ((genErr as BusinessError).code !== HUKS_ERR_ALREADY_EXISTS) {
        throw CredentialStore.wrapOperationError('huks.generateKeyItem', genErr as Object);
      }
    }
  }

  public static async encryptBytesWithHuks(
    keyAlias: string,
    aadLabel: string,
    plain: Uint8Array
  ): Promise<string> {
    await CredentialStore.ensureHuksAesKey(keyAlias);
    const random: cryptoFramework.Random = cryptoFramework.createRandom();
    const nonceBlob: cryptoFramework.DataBlob = random.generateRandomSync(12);
    const nonce: Uint8Array = nonceBlob.data;
    const aad: Uint8Array = CredentialStore.sharedEncoder.encodeInto(aadLabel);

    const props: Array<huks.HuksParam> = [
      { tag: huks.HuksTag.HUKS_TAG_ALGORITHM, value: huks.HuksKeyAlg.HUKS_ALG_AES },
      { tag: huks.HuksTag.HUKS_TAG_KEY_SIZE, value: huks.HuksKeySize.HUKS_AES_KEY_SIZE_256 },
      { tag: huks.HuksTag.HUKS_TAG_PURPOSE, value: huks.HuksKeyPurpose.HUKS_KEY_PURPOSE_ENCRYPT },
      { tag: huks.HuksTag.HUKS_TAG_BLOCK_MODE, value: huks.HuksCipherMode.HUKS_MODE_GCM },
      { tag: huks.HuksTag.HUKS_TAG_PADDING, value: huks.HuksKeyPadding.HUKS_PADDING_NONE },
      { tag: huks.HuksTag.HUKS_TAG_NONCE, value: nonce },
      { tag: huks.HuksTag.HUKS_TAG_ASSOCIATED_DATA, value: aad }
    ];
    const initOpts: huks.HuksOptions = { properties: props };
    let handleRes: huks.HuksSessionHandle;
    try {
      handleRes = await huks.initSession(keyAlias, initOpts);
    } catch (initErr) {
      throw CredentialStore.wrapOperationError('huks.encryptInitSession', initErr as Object);
    }
    let sessionFinished: boolean = false;
    try {
      const finishOpts: huks.HuksOptions = { properties: props, inData: plain };
      const cipherRes: huks.HuksReturnResult = await huks.finishSession(handleRes.handle, finishOpts);
      sessionFinished = true;
      const cipherBytes: Uint8Array = cipherRes.outData !== undefined ? cipherRes.outData : new Uint8Array(0);

      const nonceB64: string = CredentialStore.sharedBase64.encodeToStringSync(nonce);
      const cipherB64: string = CredentialStore.sharedBase64.encodeToStringSync(cipherBytes);
      return `v1:${nonceB64}:${cipherB64}`;
    } catch (finishErr) {
      throw CredentialStore.wrapOperationError('huks.encryptFinishSession', finishErr as Object);
    } finally {
      if (!sessionFinished) {
        try {
          await huks.abortSession(handleRes.handle, { properties: props });
        } catch (abErr) {
          CohavoraLogger.warn('CredentialStore', 'huksEncryptAbortSession', abErr as Object);
        }
      }
    }
  }

  public static async decryptBytesWithHuks(
    keyAlias: string,
    aadLabel: string,
    wrapped: string
  ): Promise<Uint8Array> {
    const parts: Array<string> = wrapped.split(':');
    if (parts.length !== 3 || parts[0] !== 'v1') {
      throw new Error('Malformed HUKS encrypted envelope');
    }
    const nonce: Uint8Array = CredentialStore.sharedBase64.decodeSync(parts[1]);
    const cipherAndTag: Uint8Array = CredentialStore.sharedBase64.decodeSync(parts[2]);
    const aad: Uint8Array = CredentialStore.sharedEncoder.encodeInto(aadLabel);

    const props: Array<huks.HuksParam> = [
      { tag: huks.HuksTag.HUKS_TAG_ALGORITHM, value: huks.HuksKeyAlg.HUKS_ALG_AES },
      { tag: huks.HuksTag.HUKS_TAG_KEY_SIZE, value: huks.HuksKeySize.HUKS_AES_KEY_SIZE_256 },
      { tag: huks.HuksTag.HUKS_TAG_PURPOSE, value: huks.HuksKeyPurpose.HUKS_KEY_PURPOSE_DECRYPT },
      { tag: huks.HuksTag.HUKS_TAG_BLOCK_MODE, value: huks.HuksCipherMode.HUKS_MODE_GCM },
      { tag: huks.HuksTag.HUKS_TAG_PADDING, value: huks.HuksKeyPadding.HUKS_PADDING_NONE },
      { tag: huks.HuksTag.HUKS_TAG_NONCE, value: nonce },
      { tag: huks.HuksTag.HUKS_TAG_ASSOCIATED_DATA, value: aad }
    ];
    const initOpts: huks.HuksOptions = { properties: props };
    let handleRes: huks.HuksSessionHandle;
    try {
      handleRes = await huks.initSession(keyAlias, initOpts);
    } catch (initErr) {
      throw CredentialStore.wrapOperationError('huks.decryptInitSession', initErr as Object);
    }
    let sessionFinished: boolean = false;
    try {
      const finishOpts: huks.HuksOptions = { properties: props, inData: cipherAndTag };
      const plainRes: huks.HuksReturnResult = await huks.finishSession(handleRes.handle, finishOpts);
      sessionFinished = true;
      return plainRes.outData !== undefined ? plainRes.outData : new Uint8Array(0);
    } catch (finishErr) {
      throw CredentialStore.wrapOperationError('huks.decryptFinishSession', finishErr as Object);
    } finally {
      if (!sessionFinished) {
        try {
          await huks.abortSession(handleRes.handle, { properties: props });
        } catch (abErr) {
          CohavoraLogger.warn('CredentialStore', 'huksDecryptAbortSession', abErr as Object);
        }
      }
    }
  }

  public static async ensureBiometricHuksAesKey(keyAlias: string = HUKS_BIO_KEY_ALIAS): Promise<void> {
    const queryOpts: huks.HuksOptions = { properties: [] };
    let exists: boolean = false;
    try {
      exists = await huks.isKeyItemExist(keyAlias, queryOpts);
    } catch (_err) {
      exists = false;
    }
    if (exists) {
      return;
    }

    const genProps: Array<huks.HuksParam> = [
      { tag: huks.HuksTag.HUKS_TAG_ALGORITHM, value: huks.HuksKeyAlg.HUKS_ALG_AES },
      { tag: huks.HuksTag.HUKS_TAG_KEY_SIZE, value: huks.HuksKeySize.HUKS_AES_KEY_SIZE_256 },
      {
        tag: huks.HuksTag.HUKS_TAG_PURPOSE,
        value: huks.HuksKeyPurpose.HUKS_KEY_PURPOSE_ENCRYPT | huks.HuksKeyPurpose.HUKS_KEY_PURPOSE_DECRYPT
      },
      { tag: huks.HuksTag.HUKS_TAG_BLOCK_MODE, value: huks.HuksCipherMode.HUKS_MODE_GCM },
      { tag: huks.HuksTag.HUKS_TAG_PADDING, value: huks.HuksKeyPadding.HUKS_PADDING_NONE },
      {
        tag: huks.HuksTag.HUKS_TAG_USER_AUTH_TYPE,
        value: huks.HuksUserAuthType.HUKS_USER_AUTH_TYPE_FINGERPRINT | huks.HuksUserAuthType.HUKS_USER_AUTH_TYPE_FACE
      },
      {
        tag: huks.HuksTag.HUKS_TAG_KEY_AUTH_ACCESS_TYPE,
        value: huks.HuksAuthAccessType.HUKS_AUTH_ACCESS_INVALID_NEW_BIO_ENROLL
      },
      { tag: huks.HuksTag.HUKS_TAG_CHALLENGE_TYPE, value: huks.HuksChallengeType.HUKS_CHALLENGE_TYPE_NORMAL },
      { tag: huks.HuksTag.HUKS_TAG_KEY_AUTH_PURPOSE, value: huks.HuksKeyPurpose.HUKS_KEY_PURPOSE_DECRYPT }
    ];
    try {
      await huks.generateKeyItem(keyAlias, { properties: genProps });
    } catch (genErr) {
      if ((genErr as BusinessError).code !== HUKS_ERR_ALREADY_EXISTS) {
        throw CredentialStore.wrapOperationError('huks.generateBiometricKeyItem', genErr as Object);
      }
    }
  }

  public static async encryptBytesWithBiometricHuks(
    keyAlias: string,
    aadLabel: string,
    plain: Uint8Array
  ): Promise<string> {
    await CredentialStore.ensureBiometricHuksAesKey(keyAlias);
    const random: cryptoFramework.Random = cryptoFramework.createRandom();
    const nonce: Uint8Array = random.generateRandomSync(12).data;
    const aad: Uint8Array = CredentialStore.sharedEncoder.encodeInto(aadLabel);

    const props: Array<huks.HuksParam> = [
      { tag: huks.HuksTag.HUKS_TAG_ALGORITHM, value: huks.HuksKeyAlg.HUKS_ALG_AES },
      { tag: huks.HuksTag.HUKS_TAG_KEY_SIZE, value: huks.HuksKeySize.HUKS_AES_KEY_SIZE_256 },
      { tag: huks.HuksTag.HUKS_TAG_PURPOSE, value: huks.HuksKeyPurpose.HUKS_KEY_PURPOSE_ENCRYPT },
      { tag: huks.HuksTag.HUKS_TAG_BLOCK_MODE, value: huks.HuksCipherMode.HUKS_MODE_GCM },
      { tag: huks.HuksTag.HUKS_TAG_PADDING, value: huks.HuksKeyPadding.HUKS_PADDING_NONE },
      { tag: huks.HuksTag.HUKS_TAG_NONCE, value: nonce },
      { tag: huks.HuksTag.HUKS_TAG_ASSOCIATED_DATA, value: aad }
    ];
    let handleRes: huks.HuksSessionHandle;
    try {
      handleRes = await huks.initSession(keyAlias, { properties: props });
    } catch (initErr) {
      throw CredentialStore.wrapOperationError('huks.bioEncryptInitSession', initErr as Object);
    }
    let sessionFinished: boolean = false;
    try {
      const cipherRes: huks.HuksReturnResult = await huks.finishSession(
        handleRes.handle,
        { properties: props, inData: plain }
      );
      sessionFinished = true;
      const cipherBytes: Uint8Array = cipherRes.outData !== undefined ? cipherRes.outData : new Uint8Array(0);
      const nonceB64: string = CredentialStore.sharedBase64.encodeToStringSync(nonce);
      const cipherB64: string = CredentialStore.sharedBase64.encodeToStringSync(cipherBytes);
      return `v2-bio:${nonceB64}:${cipherB64}`;
    } catch (finishErr) {
      throw CredentialStore.wrapOperationError('huks.bioEncryptFinishSession', finishErr as Object);
    } finally {
      if (!sessionFinished) {
        try {
          await huks.abortSession(handleRes.handle, { properties: props });
        } catch (abErr) {
          CohavoraLogger.warn('CredentialStore', 'huksBioEncryptAbortSession', abErr as Object);
        }
      }
    }
  }

  public static async decryptBytesWithBiometricHuks(
    keyAlias: string,
    aadLabel: string,
    wrapped: string,
    authenticateWithChallenge: (challenge: Uint8Array) => Promise<Uint8Array | null>
  ): Promise<Uint8Array> {
    const parts: Array<string> = wrapped.split(':');
    if (parts.length !== 3 || parts[0] !== 'v2-bio') {
      throw new Error('Malformed biometric HUKS encrypted envelope');
    }
    const nonce: Uint8Array = CredentialStore.sharedBase64.decodeSync(parts[1]);
    const cipherAndTag: Uint8Array = CredentialStore.sharedBase64.decodeSync(parts[2]);
    const aad: Uint8Array = CredentialStore.sharedEncoder.encodeInto(aadLabel);

    const props: Array<huks.HuksParam> = [
      { tag: huks.HuksTag.HUKS_TAG_ALGORITHM, value: huks.HuksKeyAlg.HUKS_ALG_AES },
      { tag: huks.HuksTag.HUKS_TAG_KEY_SIZE, value: huks.HuksKeySize.HUKS_AES_KEY_SIZE_256 },
      { tag: huks.HuksTag.HUKS_TAG_PURPOSE, value: huks.HuksKeyPurpose.HUKS_KEY_PURPOSE_DECRYPT },
      { tag: huks.HuksTag.HUKS_TAG_BLOCK_MODE, value: huks.HuksCipherMode.HUKS_MODE_GCM },
      { tag: huks.HuksTag.HUKS_TAG_PADDING, value: huks.HuksKeyPadding.HUKS_PADDING_NONE },
      { tag: huks.HuksTag.HUKS_TAG_CHALLENGE_TYPE, value: huks.HuksChallengeType.HUKS_CHALLENGE_TYPE_NORMAL },
      { tag: huks.HuksTag.HUKS_TAG_NONCE, value: nonce },
      { tag: huks.HuksTag.HUKS_TAG_ASSOCIATED_DATA, value: aad }
    ];
    let handleRes: huks.HuksSessionHandle;
    try {
      handleRes = await huks.initSession(keyAlias, { properties: props });
    } catch (initErr) {
      throw CredentialStore.wrapOperationError('huks.bioDecryptInitSession', initErr as Object);
    }
    let sessionFinished: boolean = false;
    try {
      const challenge: Uint8Array | undefined = handleRes.challenge;
      if (challenge === undefined || challenge.byteLength === 0) {
        throw new Error('HUKS biometric session challenge unavailable');
      }
      const authToken: Uint8Array | null = await authenticateWithChallenge(challenge);
      if (authToken === null || authToken.byteLength === 0) {
        throw new Error('Biometric authentication cancelled or token missing');
      }
      const plainRes: huks.HuksReturnResult = await huks.finishSession(
        handleRes.handle,
        { properties: props, inData: cipherAndTag },
        authToken
      );
      sessionFinished = true;
      return plainRes.outData !== undefined ? plainRes.outData : new Uint8Array(0);
    } catch (finishErr) {
      if (finishErr instanceof Error) {
        throw finishErr;
      }
      throw CredentialStore.wrapOperationError('huks.bioDecryptFinishSession', finishErr as Object);
    } finally {
      if (!sessionFinished) {
        try {
          await huks.abortSession(handleRes.handle, { properties: props });
        } catch (abErr) {
          CohavoraLogger.warn('CredentialStore', 'huksBioDecryptAbortSession', abErr as Object);
        }
      }
    }
  }

  private async encryptWithHuks(aadLabel: string, plain: Uint8Array): Promise<string> {
    return CredentialStore.encryptBytesWithHuks(HUKS_KEY_ALIAS, aadLabel, plain);
  }

  private async decryptWithHuks(aadLabel: string, wrapped: string): Promise<Uint8Array> {
    return CredentialStore.decryptBytesWithHuks(HUKS_KEY_ALIAS, aadLabel, wrapped);
  }
}
