// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { preferences } from '@kit.ArkData';
import { common } from '@kit.AbilityKit';
import { BusinessError } from '@kit.BasicServicesKit';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { JSON, util } from '@kit.ArkTS';
import {
  AiSecretStoragePolicy,
  DEFAULT_AI_AGENT_PROFILE_ID,
  DEFAULT_AI_SPEECH_PROFILE_ID
} from 'core_model';
import { CredentialStore } from './CredentialStore';

const AI_SECRETS_PREFS_NAME: string = 'cohavora_ai_agent_secrets';
const AI_HUKS_KEY_ALIAS: string = 'cohavora_ai_agent_secret_aes256_gcm_v1';
const AI_ASSET_ALIAS_PREFIX: string = 'cohavora.ai.secret.';
const CHAT_KEY_PREFIX: string = 'chat:';
const SPEECH_KEY_PREFIX: string = 'speech:';
const MAX_SCOPE_KEY_LENGTH: number = 64;
const MAX_PROFILE_ID_LENGTH: number = 64;
const MAX_STORAGE_KEY_LENGTH: number = 160;
const AI_SECRET_LOG_DOMAIN: number = 0xd001;
const AI_SECRET_LOG_TAG: string = 'AiSecretStore';

/**
 * Hardware-backed & MemoryOnly tiered API secret store for AI chat/speech profiles.
 * Decoupled from account login sessions so account logout never wipes EncryptedStore keys.
 */
export class AiSecretStore {
  private static sharedInstance: AiSecretStore | null = null;
  private readonly prefs: preferences.Preferences | null;
  private readonly encoder: util.TextEncoder = new util.TextEncoder('utf-8');
  private readonly decoder: util.TextDecoder = util.TextDecoder.create('utf-8');
  private readonly memorySecrets: Map<string, string> = new Map<string, string>();
  private readonly trackedPolicies: Map<string, AiSecretStoragePolicy> =
    new Map<string, AiSecretStoragePolicy>();

  public static getShared(context: common.Context): AiSecretStore {
    if (AiSecretStore.sharedInstance === null) {
      let storeCtx: common.Context = context;
      try {
        const appCtx = context.getApplicationContext();
        if (appCtx !== undefined && appCtx !== null) {
          storeCtx = appCtx;
        }
      } catch (_ctxErr) {
      }
      AiSecretStore.sharedInstance = new AiSecretStore(storeCtx);
    }
    return AiSecretStore.sharedInstance;
  }

  constructor(context: common.Context) {
    let openedPrefs: preferences.Preferences | null = null;
    try {
      const opts: preferences.Options = { name: AI_SECRETS_PREFS_NAME };
      openedPrefs = preferences.getPreferencesSync(context, opts);
    } catch (err) {
      const bErr: BusinessError = err as BusinessError;
      this.logStorageError(
        'openPreferences',
        typeof bErr.code === 'number' ? bErr.code : 0,
        typeof bErr.message === 'string' ? bErr.message : ''
      );
    }
    this.prefs = openedPrefs;
  }

  public static chatKey(profileId: string): string {
    return `${CHAT_KEY_PREFIX}${AiSecretStore.normalizeProfileId(profileId, DEFAULT_AI_AGENT_PROFILE_ID)}`;
  }

  public static speechKey(profileId: string): string {
    return `${SPEECH_KEY_PREFIX}${AiSecretStore.normalizeProfileId(profileId, DEFAULT_AI_SPEECH_PROFILE_ID)}`;
  }

  public static scopedChatKey(scopeKey: string, profileId: string): string {
    const normScope: string = AiSecretStore.normalizeScopeKey(scopeKey);
    if (normScope.length === 0) {
      return AiSecretStore.chatKey(profileId);
    }
    const normProfile: string = AiSecretStore.normalizeProfileId(profileId, DEFAULT_AI_AGENT_PROFILE_ID);
    return `${CHAT_KEY_PREFIX}${normScope}_${normProfile}`;
  }

  public static scopedSpeechKey(scopeKey: string, profileId: string): string {
    const normScope: string = AiSecretStore.normalizeScopeKey(scopeKey);
    if (normScope.length === 0) {
      return AiSecretStore.speechKey(profileId);
    }
    const normProfile: string = AiSecretStore.normalizeProfileId(profileId, DEFAULT_AI_SPEECH_PROFILE_ID);
    return `${SPEECH_KEY_PREFIX}${normScope}_${normProfile}`;
  }

  public static normalizeScopeKey(raw: string): string {
    return AiSecretStore.sanitizeIdentifierChars(raw, MAX_SCOPE_KEY_LENGTH);
  }

  public static normalizeProfileId(
    raw: string,
    fallback: string = DEFAULT_AI_AGENT_PROFILE_ID
  ): string {
    const clean: string = AiSecretStore.sanitizeIdentifierChars(raw, MAX_PROFILE_ID_LENGTH);
    return clean.length > 0 ? clean : fallback;
  }

  private static sanitizeIdentifierChars(raw: string, maxLen: number): string {
    let clean: string = '';
    const trimmed: string = raw.trim();
    for (let i: number = 0; i < trimmed.length; i++) {
      const ch: string = trimmed.charAt(i);
      const code: number = trimmed.charCodeAt(i);
      const isAlphaNum: boolean =
        (code >= 0x30 && code <= 0x39) ||
        (code >= 0x41 && code <= 0x5a) ||
        (code >= 0x61 && code <= 0x7a);
      if (isAlphaNum || ch === '_' || ch === '-') {
        clean += ch;
        if (clean.length >= maxLen) {
          break;
        }
      }
    }
    return clean;
  }

  public static normalizeStorageKey(rawKey: string): string {
    const trimmed: string = rawKey.trim();
    if (trimmed.length === 0) {
      return `${CHAT_KEY_PREFIX}${DEFAULT_AI_AGENT_PROFILE_ID}`;
    }
    let clean: string = '';
    for (let i: number = 0; i < trimmed.length; i++) {
      const ch: string = trimmed.charAt(i);
      const code: number = trimmed.charCodeAt(i);
      const isAlphaNum: boolean =
        (code >= 0x30 && code <= 0x39) ||
        (code >= 0x41 && code <= 0x5a) ||
        (code >= 0x61 && code <= 0x7a);
      if (isAlphaNum || ch === '_' || ch === '-' || ch === ':') {
        clean += ch;
        if (clean.length >= MAX_STORAGE_KEY_LENGTH) {
          break;
        }
      }
    }
    return clean.length > 0 ? clean : `${CHAT_KEY_PREFIX}${DEFAULT_AI_AGENT_PROFILE_ID}`;
  }

  public async preloadSecrets(
    profileKeys: Array<string>,
    policies: Map<string, AiSecretStoragePolicy>
  ): Promise<void> {
    for (let i: number = 0; i < profileKeys.length; i++) {
      const rawKey: string = profileKeys[i];
      const normKey: string = AiSecretStore.normalizeStorageKey(rawKey);
      const policy: AiSecretStoragePolicy =
        policies.get(rawKey) ??
        policies.get(normKey) ??
        this.trackedPolicies.get(normKey) ??
        AiSecretStoragePolicy.ENCRYPTED_STORE;
      this.trackedPolicies.set(normKey, policy);
      if (policy === AiSecretStoragePolicy.MEMORY_ONLY) {
        await this.removeDiskSecret(normKey);
        continue;
      }
      const existingCached: string = this.memorySecrets.get(normKey) ?? '';
      if (existingCached.length > 0) {
        continue;
      }
      const diskSecret: string = await this.readSecretFromDisk(normKey);
      if (diskSecret.length > 0) {
        this.memorySecrets.set(normKey, diskSecret);
      }
    }
  }

  public getCachedSecret(profileKey: string): string {
    const normKey: string = AiSecretStore.normalizeStorageKey(profileKey);
    return this.memorySecrets.get(normKey) ?? '';
  }

  public hasCachedSecret(profileKey: string): boolean {
    const normKey: string = AiSecretStore.normalizeStorageKey(profileKey);
    const val: string = this.memorySecrets.get(normKey) ?? '';
    return val.length > 0;
  }

  public async isPersistedOnDisk(profileKey: string): Promise<boolean> {
    const normKey: string = AiSecretStore.normalizeStorageKey(profileKey);
    if (this.trackedPolicies.get(normKey) === AiSecretStoragePolicy.MEMORY_ONLY) {
      return false;
    }
    try {
      const diskSecret: string = await this.readSecretFromDisk(normKey);
      return diskSecret.length > 0;
    } catch (err) {
      const bErr: BusinessError = err as BusinessError;
      this.logStorageError(
        'isPersistedOnDisk',
        typeof bErr.code === 'number' ? bErr.code : 0,
        typeof bErr.message === 'string' ? bErr.message : ''
      );
      return false;
    }
  }

  public async getSecret(profileKey: string, policy: AiSecretStoragePolicy): Promise<string> {
    const normKey: string = AiSecretStore.normalizeStorageKey(profileKey);
    this.trackedPolicies.set(normKey, policy);
    if (policy === AiSecretStoragePolicy.MEMORY_ONLY) {
      await this.removeDiskSecret(normKey);
      return this.memorySecrets.get(normKey) ?? '';
    }
    const cached: string = this.memorySecrets.get(normKey) ?? '';
    if (cached.length > 0) {
      return cached;
    }
    const loaded: string = await this.readSecretFromDisk(normKey);
    if (loaded.length > 0) {
      this.memorySecrets.set(normKey, loaded);
    }
    return loaded;
  }

  public async setSecret(
    profileKey: string,
    secret: string,
    policy: AiSecretStoragePolicy
  ): Promise<void> {
    const normKey: string = AiSecretStore.normalizeStorageKey(profileKey);
    const cleanSecret: string = secret.trim();
    this.trackedPolicies.set(normKey, policy);
    if (cleanSecret.length === 0) {
      await this.deleteSecret(normKey);
      return;
    }
    if (policy === AiSecretStoragePolicy.MEMORY_ONLY) {
      this.memorySecrets.set(normKey, cleanSecret);
      await this.removeDiskSecret(normKey);
      return;
    }
    // Retain in-memory fallback before disk persistence so AssetStore/HUKS failures never lose the key.
    this.memorySecrets.set(normKey, cleanSecret);
    await this.writeSecretToDisk(normKey, cleanSecret);
  }

  public async migratePolicy(
    profileKey: string,
    fromPolicy: AiSecretStoragePolicy,
    toPolicy: AiSecretStoragePolicy
  ): Promise<void> {
    const normKey: string = AiSecretStore.normalizeStorageKey(profileKey);
    const current: string = await this.getSecret(normKey, fromPolicy);
    this.trackedPolicies.set(normKey, toPolicy);
    if (toPolicy === AiSecretStoragePolicy.MEMORY_ONLY) {
      if (current.length > 0) {
        this.memorySecrets.set(normKey, current);
      } else {
        this.memorySecrets.delete(normKey);
      }
      await this.removeDiskSecret(normKey);
      return;
    }
    if (current.length === 0) {
      return;
    }
    this.memorySecrets.set(normKey, current);
    await this.writeSecretToDisk(normKey, current);
  }

  public async cloneSecret(
    srcKey: string,
    dstKey: string,
    dstPolicy: AiSecretStoragePolicy
  ): Promise<void> {
    const srcNorm: string = AiSecretStore.normalizeStorageKey(srcKey);
    const dstNorm: string = AiSecretStore.normalizeStorageKey(dstKey);
    let sourceSecret: string = this.memorySecrets.get(srcNorm) ?? '';
    if (sourceSecret.length === 0 &&
      this.trackedPolicies.get(srcNorm) !== AiSecretStoragePolicy.MEMORY_ONLY) {
      sourceSecret = await this.readSecretFromDisk(srcNorm);
    }
    if (sourceSecret.length === 0) {
      return;
    }
    await this.setSecret(dstNorm, sourceSecret, dstPolicy);
  }

  public async deleteSecret(profileKey: string): Promise<void> {
    const normKey: string = AiSecretStore.normalizeStorageKey(profileKey);
    this.memorySecrets.delete(normKey);
    this.trackedPolicies.delete(normKey);
    await this.removeDiskSecret(normKey);
  }

  public clearAllMemoryCache(): void {
    this.memorySecrets.clear();
  }

  public clearMemorySecrets(profileKeysOnlyMemory?: Array<string>): void {
    if (profileKeysOnlyMemory !== undefined) {
      for (let i: number = 0; i < profileKeysOnlyMemory.length; i++) {
        const normKey: string = AiSecretStore.normalizeStorageKey(profileKeysOnlyMemory[i]);
        this.memorySecrets.delete(normKey);
      }
      return;
    }
    const keysToDelete: Array<string> = [];
    this.memorySecrets.forEach((_val: string, key: string) => {
      if (this.trackedPolicies.get(key) !== AiSecretStoragePolicy.ENCRYPTED_STORE) {
        keysToDelete.push(key);
      }
    });
    for (let i: number = 0; i < keysToDelete.length; i++) {
      this.memorySecrets.delete(keysToDelete[i]);
    }
  }

  private assetAlias(normKey: string): string {
    return `${AI_ASSET_ALIAS_PREFIX}${normKey}`;
  }

  private async writeSecretToDisk(normKey: string, cleanSecret: string): Promise<boolean> {
    if (this.prefs === null) {
      this.logStorageError('writeSecretToDisk', 0, 'preferences unavailable');
      return false;
    }
    try {
      const payload: Record<string, Object> = {};
      payload['profileId'] = normKey;
      payload['secret'] = cleanSecret;
      const plainBytes: Uint8Array = this.encoder.encodeInto(JSON.stringify(payload));
      await CredentialStore.writeSecretWithHuksFallback(
        this.prefs,
        AI_HUKS_KEY_ALIAS,
        this.assetAlias(normKey),
        plainBytes
      );
      return true;
    } catch (err) {
      const bErr: BusinessError = err as BusinessError;
      this.logStorageError(
        'writeSecretToDisk',
        typeof bErr.code === 'number' ? bErr.code : 0,
        typeof bErr.message === 'string' ? bErr.message : ''
      );
      return false;
    }
  }

  private async readSecretFromDisk(normKey: string): Promise<string> {
    if (this.prefs === null) {
      return '';
    }
    const alias: string = this.assetAlias(normKey);
    let plainBytes: Uint8Array | null = null;
    try {
      plainBytes = await CredentialStore.readSecretWithHuksFallback(
        this.prefs,
        AI_HUKS_KEY_ALIAS,
        alias
      );
    } catch (err) {
      const bErr: BusinessError = err as BusinessError;
      this.logStorageError(
        'readSecretFromDisk',
        typeof bErr.code === 'number' ? bErr.code : 0,
        typeof bErr.message === 'string' ? bErr.message : ''
      );
      return '';
    }
    if (plainBytes === null) {
      return '';
    }
    try {
      const jsonText: string = this.decoder.decodeToString(plainBytes);
      const parsed: Object | null = JSON.parse(jsonText);
      if (parsed === null || typeof parsed !== 'object' || Array.isArray(parsed)) {
        await this.removeDiskSecret(normKey);
        return '';
      }
      const record: Record<string, Object> = parsed as Record<string, Object>;
      const storedProfileId: string = String(record['profileId'] ?? '');
      if (storedProfileId !== normKey) {
        await this.removeDiskSecret(normKey);
        return '';
      }
      const secret: string = String(record['secret'] ?? '').trim();
      if (secret.length === 0) {
        await this.removeDiskSecret(normKey);
        return '';
      }
      return secret;
    } catch (_parseErr) {
      await this.removeDiskSecret(normKey);
      return '';
    }
  }

  private async removeDiskSecret(normKey: string): Promise<void> {
    if (this.prefs === null) {
      return;
    }
    try {
      await CredentialStore.removeSecretWithFallback(this.prefs, this.assetAlias(normKey));
    } catch (err) {
      const bErr: BusinessError = err as BusinessError;
      this.logStorageError(
        'removeDiskSecret',
        typeof bErr.code === 'number' ? bErr.code : 0,
        typeof bErr.message === 'string' ? bErr.message : ''
      );
    }
  }

  private logStorageError(operation: string, code: number, message: string): void {
    const safeMsg: string = message.slice(0, 128);
    try {
      hilog.error(
        AI_SECRET_LOG_DOMAIN,
        AI_SECRET_LOG_TAG,
        '%{public}s failed (code=%{public}d, detail=%{public}s)',
        operation,
        code,
        safeMsg
      );
    } catch (_logErr) {
    }
  }
}
