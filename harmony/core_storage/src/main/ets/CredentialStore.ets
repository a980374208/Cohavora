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
import { AccountScope } from './AccountScope';

const CREDENTIAL_PREFS_NAME: string = 'cohavora_wrapped_credentials';
const ACTIVE_SCOPE_KEY: string = 'active_account_scope';
const KEY_REMEMBER_ACCOUNT: string = 'pref_remember_account';
const KEY_AUTO_LOGIN: string = 'pref_auto_login';
const KEY_LAST_ACCOUNT: string = 'pref_last_account';
const KEY_BIOMETRIC_PROTECTED: string = 'pref_biometric_protected';
const HUKS_KEY_ALIAS: string = 'cohavora_credential_aes256_gcm_v1';
const HUKS_ERR_ALREADY_EXISTS: number = 12000017;
const ASSET_ALIAS_PREFIX: string = 'cohavora.session.';
const SERVICE_KEY_PREFIX: string = 'cohavora.service.';
const ASSET_ERR_NOT_FOUND: number = 24000002;
const ASSET_ERR_DUPLICATED: number = 24000003;
const ASSET_ERR_ACCESS_DENIED: number = 24000004;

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
    } catch (_err) {
    }
  }

  public isBiometricProtected(): boolean {
    return Boolean(this.prefs.getSync(KEY_BIOMETRIC_PROTECTED, false));
  }

  public async setBiometricProtected(enabled: boolean): Promise<void> {
    try {
      this.prefs.putSync(KEY_BIOMETRIC_PROTECTED, enabled);
      await this.prefs.flush();
    } catch (_err) {
    }
  }

  public static async writeAssetBytes(
    alias: string,
    plainBytes: Uint8Array,
    requireBiometricAuth: boolean
  ): Promise<void> {
    const aliasBytes: Uint8Array = CredentialStore.sharedEncoder.encodeInto(alias);
    const attrs: asset.AssetMap = new Map<asset.Tag, asset.Value>();
    attrs.set(asset.Tag.ALIAS, aliasBytes);
    attrs.set(asset.Tag.SECRET, plainBytes);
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
        const queryMap: asset.AssetMap = new Map<asset.Tag, asset.Value>();
        queryMap.set(asset.Tag.ALIAS, aliasBytes);
        const updateMap: asset.AssetMap = new Map<asset.Tag, asset.Value>();
        updateMap.set(asset.Tag.SECRET, plainBytes);
        await asset.update(queryMap, updateMap);
      } else {
        throw err as Error;
      }
    }
  }

  public static async removeAssetBytes(alias: string): Promise<void> {
    const query: asset.AssetMap = new Map<asset.Tag, asset.Value>();
    query.set(asset.Tag.ALIAS, CredentialStore.sharedEncoder.encodeInto(alias));
    try {
      await asset.remove(query);
    } catch (err) {
      if ((err as BusinessError).code !== ASSET_ERR_NOT_FOUND) {
        throw err as Error;
      }
    }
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
    } catch (_assetErr) {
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
    const query: asset.AssetMap = new Map<asset.Tag, asset.Value>();
    query.set(asset.Tag.ALIAS, CredentialStore.sharedEncoder.encodeInto(alias));
    query.set(asset.Tag.RETURN_TYPE, asset.ReturnType.ALL);
    try {
      const rows: Array<asset.AssetMap> = await asset.query(query);
      const secret: asset.Value | undefined = rows.length > 0 ? rows[0].get(asset.Tag.SECRET) : undefined;
      if (secret instanceof Uint8Array) {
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
    } catch (_decErr) {
      return null;
    }
  }

  public static async removeSecretWithFallback(
    prefs: preferences.Preferences,
    alias: string
  ): Promise<void> {
    try {
      await CredentialStore.removeAssetBytes(alias);
    } catch (_rmErr) {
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

  public async clearServiceKeys(keys: Array<string>): Promise<void> {
    if (keys.length === 0) {
      return;
    }
    let batchDone: boolean = false;
    if (deviceInfo.sdkApiVersion >= 26) {
      const queries: Array<asset.AssetMap> = [];
      for (let i: number = 0; i < keys.length; i++) {
        const q: asset.AssetMap = new Map<asset.Tag, asset.Value>();
        q.set(asset.Tag.ALIAS, this.encoder.encodeInto(`${SERVICE_KEY_PREFIX}${keys[i]}`));
        queries.push(q);
      }
      try {
        await asset.batchRemove(queries);
        batchDone = true;
      } catch (_batchErr) {
        batchDone = false;
      }
    }
    if (!batchDone) {
      for (let i: number = 0; i < keys.length; i++) {
        try {
          await this.removeAssetByAliasAsync(`${SERVICE_KEY_PREFIX}${keys[i]}`);
        } catch (_rmErr) {
        }
      }
    }
    let dirty: boolean = false;
    for (let i: number = 0; i < keys.length; i++) {
      const alias: string = `${SERVICE_KEY_PREFIX}${keys[i]}`;
      if (this.prefs.hasSync(alias)) {
        this.prefs.deleteSync(alias);
        dirty = true;
      }
    }
    if (dirty) {
      await this.prefs.flush();
    }
  }

  public async putServiceKey(key: string, value: string): Promise<void> {
    const alias: string = `${SERVICE_KEY_PREFIX}${key}`;
    if (value.length === 0) {
      await this.removeServiceKey(key);
      return;
    }
    const plainBytes: Uint8Array = this.encoder.encodeInto(value);
    await CredentialStore.writeSecretWithHuksFallback(this.prefs, HUKS_KEY_ALIAS, alias, plainBytes);
  }

  public async removeServiceKey(key: string): Promise<void> {
    const alias: string = `${SERVICE_KEY_PREFIX}${key}`;
    await CredentialStore.removeSecretWithFallback(this.prefs, alias);
  }

  public async getServiceKey(key: string): Promise<string> {
    const alias: string = `${SERVICE_KEY_PREFIX}${key}`;
    const bytes: Uint8Array | null = await CredentialStore.readSecretWithHuksFallback(
      this.prefs,
      HUKS_KEY_ALIAS,
      alias
    );
    return bytes !== null ? this.decoder.decodeToString(bytes) : '';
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
    } catch (_err) {
      return false;
    }
  }

  public async saveSession(
    session: AuthSession,
    protectWithBiometric: boolean = this.isBiometricProtected()
  ): Promise<void> {
    const scope: AccountScope = AccountScope.create(session.serverBaseUrl, session.userId);
    const alias: string = `${ASSET_ALIAS_PREFIX}${scope.scopeKey}`;
    const serialized: string = JSON.stringify(session);
    const plainBytes: Uint8Array = this.encoder.encodeInto(serialized);

    let assetSaved: boolean = false;
    let storedWithBiometric: boolean = false;
    try {
      await this.writeAssetAsync(alias, plainBytes, protectWithBiometric);
      assetSaved = true;
      storedWithBiometric = protectWithBiometric;
    } catch (_bioErr) {
      if (protectWithBiometric) {
        try {
          await this.writeAssetAsync(alias, plainBytes, false);
          assetSaved = true;
          storedWithBiometric = false;
        } catch (_plainErr) {
          assetSaved = false;
        }
      } else {
        assetSaved = false;
      }
    }

    if (!assetSaved) {
      const wrappedEnvelope: string = await this.encryptWithHuks(scope.scopeKey, plainBytes);
      this.prefs.putSync(alias, wrappedEnvelope);
      storedWithBiometric = false;
    } else if (this.prefs.hasSync(alias)) {
      this.prefs.deleteSync(alias);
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
    if (activeScope.trim().length === 0) {
      return null;
    }
    const alias: string = `${ASSET_ALIAS_PREFIX}${activeScope}`;

    if (this.isBiometricProtected()) {
      const preQueryMap: asset.AssetMap = new Map<asset.Tag, asset.Value>();
      preQueryMap.set(asset.Tag.ALIAS, this.encoder.encodeInto(alias));
      const challenge: Uint8Array = await asset.preQuery(preQueryMap);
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
        } catch (_postErr) {
        }
      }
    }

    let challenge: Uint8Array;
    try {
      challenge = cryptoFramework.createRandom().generateRandomSync(16).data;
    } catch (_rngErr) {
      return null;
    }
    const token: Uint8Array | null = await authenticateWithChallenge(challenge);
    if (token === null) {
      return null;
    }
    return this.loadSessionByScopeKey(activeScope);
  }

  public async clearSession(serverBaseUrl: string, userId: string): Promise<void> {
    const scope: AccountScope = AccountScope.create(serverBaseUrl, userId);
    const alias: string = `${ASSET_ALIAS_PREFIX}${scope.scopeKey}`;

    try {
      await this.removeAssetByAliasAsync(alias);
    } catch (_rmErr) {
    }

    let dirty: boolean = false;
    if (this.prefs.hasSync(alias)) {
      this.prefs.deleteSync(alias);
      dirty = true;
    }
    const activeScope: string = String(this.prefs.getSync(ACTIVE_SCOPE_KEY, ''));
    if (activeScope === scope.scopeKey) {
      this.prefs.deleteSync(ACTIVE_SCOPE_KEY);
      this.prefs.putSync(KEY_BIOMETRIC_PROTECTED, false);
      dirty = true;
    }
    if (dirty) {
      await this.prefs.flush();
    }
  }

  public isSessionExpired(session: AuthSession, nowMs: number = Date.now()): boolean {
    if (session.imToken.trim().length === 0 && session.chatToken.trim().length === 0) {
      return true;
    }
    if (session.expiresAtMs > 0 && nowMs >= session.expiresAtMs) {
      return true;
    }
    return false;
  }

  private async loadSessionByScopeKey(scopeKey: string): Promise<AuthSession | null> {
    const alias: string = `${ASSET_ALIAS_PREFIX}${scopeKey}`;
    try {
      const query: asset.AssetMap = new Map<asset.Tag, asset.Value>();
      query.set(asset.Tag.ALIAS, this.encoder.encodeInto(alias));
      query.set(asset.Tag.RETURN_TYPE, asset.ReturnType.ALL);
      const results: Array<asset.AssetMap> = await asset.query(query);
      if (results.length > 0) {
        const secretVal: asset.Value | undefined = results[0].get(asset.Tag.SECRET);
        if (secretVal instanceof Uint8Array) {
          const decodedText: string = this.decoder.decodeToString(secretVal);
          return this.parseAuthSession(decodedText);
        }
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
    } catch (_) {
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
      const userId: string = String(record['userId'] ?? '');
      const serverBaseUrl: string = String(record['serverBaseUrl'] ?? '');
      if (userId.length === 0 || serverBaseUrl.length === 0) {
        return null;
      }
      return {
        serverBaseUrl: serverBaseUrl,
        userId: userId,
        imToken: String(record['imToken'] ?? ''),
        chatToken: String(record['chatToken'] ?? ''),
        nickname: String(record['nickname'] ?? ''),
        faceUrl: String(record['faceUrl'] ?? ''),
        expiresAtMs: Number(record['expiresAtMs'] ?? 0),
        allowHttpCleartext: Boolean(record['allowHttpCleartext'] ?? true)
      };
    } catch (_) {
      return null;
    }
  }

  public static async ensureHuksAesKey(keyAlias: string = HUKS_KEY_ALIAS): Promise<void> {
    const queryOpts: huks.HuksOptions = { properties: [] };
    let exists: boolean = false;
    try {
      exists = await huks.isKeyItemExist(keyAlias, queryOpts);
    } catch (_) {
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
        throw genErr as Error;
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
    const handleRes: huks.HuksSessionHandle = await huks.initSession(keyAlias, initOpts);
    let sessionFinished: boolean = false;
    try {
      const finishOpts: huks.HuksOptions = { properties: props, inData: plain };
      const cipherRes: huks.HuksReturnResult = await huks.finishSession(handleRes.handle, finishOpts);
      sessionFinished = true;
      const cipherBytes: Uint8Array = cipherRes.outData !== undefined ? cipherRes.outData : new Uint8Array(0);

      const nonceB64: string = CredentialStore.sharedBase64.encodeToStringSync(nonce);
      const cipherB64: string = CredentialStore.sharedBase64.encodeToStringSync(cipherBytes);
      return `v1:${nonceB64}:${cipherB64}`;
    } finally {
      if (!sessionFinished) {
        try {
          await huks.abortSession(handleRes.handle, { properties: props });
        } catch (_abErr) {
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
    const handleRes: huks.HuksSessionHandle = await huks.initSession(keyAlias, initOpts);
    let sessionFinished: boolean = false;
    try {
      const finishOpts: huks.HuksOptions = { properties: props, inData: cipherAndTag };
      const plainRes: huks.HuksReturnResult = await huks.finishSession(handleRes.handle, finishOpts);
      sessionFinished = true;
      return plainRes.outData !== undefined ? plainRes.outData : new Uint8Array(0);
    } finally {
      if (!sessionFinished) {
        try {
          await huks.abortSession(handleRes.handle, { properties: props });
        } catch (_abErr) {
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
