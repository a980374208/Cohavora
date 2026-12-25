// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import * as fs from 'fs';
import * as path from 'path';
import { hvigor, HvigorNode, HvigorPlugin } from '@ohos/hvigor';
import { appTasks, OhosAppContext, OhosHapContext, OhosPluginId } from '@ohos/hvigor-ohos-plugin';

const UPDATE_PUBKEY_METADATA_NAME = 'cohavora.update.ed25519PublicKeyHex';
const HEX64_REGEX = /^[0-9a-fA-F]{64}$/;
const ALL_ZERO_HEX64_REGEX = /^0{64}$/;

const SIGNING_ENV_KEYS = [
  'COHAVORA_OHOS_STORE_FILE',
  'COHAVORA_OHOS_STORE_PASSWORD',
  'COHAVORA_OHOS_KEY_ALIAS',
  'COHAVORA_OHOS_KEY_PASSWORD',
  'COHAVORA_OHOS_PROFILE',
  'COHAVORA_OHOS_CERTPATH'
] as const;

function readEnvTrimmed(key: string): string {
  const raw = process.env[key];
  return typeof raw === 'string' ? raw.trim() : '';
}

function validateUpdatePublicKeyHex(rawHex: string): string {
  const normalized = rawHex.trim().toLowerCase();
  if (!HEX64_REGEX.test(normalized) || ALL_ZERO_HEX64_REGEX.test(normalized)) {
    throw new Error(
      `Invalid COHAVORA_OHOS_UPDATE_PUBLIC_KEY_HEX: expected 64 non-zero hex characters.`
    );
  }
  return normalized;
}

function isLocalUnsignedReleaseAllowed(): boolean {
  return readEnvTrimmed('COHAVORA_OHOS_ALLOW_LOCAL_UNSIGNED_RELEASE') === '1';
}

function isExternalReleaseSigningEnabled(): boolean {
  return readEnvTrimmed('COHAVORA_OHOS_EXTERNAL_SIGN') === '1';
}

function configureReleaseSigning(appContext: OhosAppContext): void {
  const presentKeys = SIGNING_ENV_KEYS.filter((k) => readEnvTrimmed(k).length > 0);
  if (presentKeys.length === 0) {
    if (isLocalUnsignedReleaseAllowed()) {
      return;
    }
    throw new Error(
      `OHOS release build requires signing env vars (${SIGNING_ENV_KEYS.join(', ')}); ` +
        `set COHAVORA_OHOS_ALLOW_LOCAL_UNSIGNED_RELEASE=1 only for local obfuscation verification.`
    );
  }
  if (presentKeys.length !== SIGNING_ENV_KEYS.length) {
    const missingKeys = SIGNING_ENV_KEYS.filter((k) => readEnvTrimmed(k).length === 0);
    throw new Error(
      `Incomplete OHOS release signing env vars; missing: ${missingKeys.join(', ')}`
    );
  }

  if (isExternalReleaseSigningEnabled()) {
    // Headless CI signs the produced unsigned .hap/.app directly with hap-sign-tool.jar
    // because hvigor's DecipherUtil requires DevEco Studio AES-GCM ciphertext + material/.
    return;
  }

  const signAlg = readEnvTrimmed('COHAVORA_OHOS_SIGN_ALG') || 'SHA256withECDSA';
  const profileOpt = appContext.getBuildProfileOpt();
  profileOpt.app.signingConfigs = [
    {
      name: 'release',
      type: 'HarmonyOS',
      material: {
        storeFile: readEnvTrimmed('COHAVORA_OHOS_STORE_FILE'),
        storePassword: readEnvTrimmed('COHAVORA_OHOS_STORE_PASSWORD'),
        keyAlias: readEnvTrimmed('COHAVORA_OHOS_KEY_ALIAS'),
        keyPassword: readEnvTrimmed('COHAVORA_OHOS_KEY_PASSWORD'),
        signAlg,
        profile: readEnvTrimmed('COHAVORA_OHOS_PROFILE'),
        certpath: readEnvTrimmed('COHAVORA_OHOS_CERTPATH')
      }
    }
  ];

  if (Array.isArray(profileOpt.app.products)) {
    for (const product of profileOpt.app.products) {
      product.signingConfig = 'release';
    }
  }
  appContext.setBuildProfileOpt(profileOpt);
}

function injectEntryUpdatePublicKeyMetadata(entryContext: OhosHapContext, pubKeyHex: string): void {
  const moduleJsonOpt = entryContext.getModuleJsonOpt();
  if (!moduleJsonOpt || !moduleJsonOpt.module) {
    return;
  }
  const metadata = Array.isArray(moduleJsonOpt.module.metadata)
    ? moduleJsonOpt.module.metadata
    : [];
  let updated = false;
  for (const item of metadata) {
    if (item && item.name === UPDATE_PUBKEY_METADATA_NAME) {
      item.value = pubKeyHex;
      updated = true;
    }
  }
  if (!updated) {
    metadata.push({
      name: UPDATE_PUBKEY_METADATA_NAME,
      value: pubKeyHex
    });
  }
  moduleJsonOpt.module.metadata = metadata;
  entryContext.setModuleJsonOpt(moduleJsonOpt);
}

function configureLocalDebugSigningIfPresent(appContext: OhosAppContext): void {
  const localSignConfig = path.join(__dirname, '.sign', 'sign-config.json5');
  if (!fs.existsSync(localSignConfig)) {
    return;
  }
  const profileOpt = appContext.getBuildProfileOpt();
  if (!Array.isArray(profileOpt.app.products)) {
    return;
  }
  let updated = false;
  for (const product of profileOpt.app.products) {
    if (!product.signingConfig) {
      product.signingConfig = 'default';
      updated = true;
    }
  }
  if (updated) {
    appContext.setBuildProfileOpt(profileOpt);
  }
}

function cohavoraReleaseConfigPlugin(): HvigorPlugin {
  return {
    pluginId: 'cohavoraReleaseConfigPlugin',
    apply(rootNode: HvigorNode): void {
      rootNode.afterNodeEvaluate((evaluatedRoot: HvigorNode) => {
        const appContext = evaluatedRoot.getContext(OhosPluginId.OHOS_APP_PLUGIN) as OhosAppContext | undefined;
        if (!appContext) {
          return;
        }
        const buildMode = (appContext.getBuildMode() || 'debug').trim().toLowerCase();
        if (buildMode === 'release') {
          configureReleaseSigning(appContext);
        } else {
          configureLocalDebugSigningIfPresent(appContext);
        }
      });

      hvigor.afterNodeEvaluate((node: HvigorNode) => {
        if (node.getNodeName() !== 'entry') {
          return;
        }
        const hapContext = node.getContext(OhosPluginId.OHOS_HAP_PLUGIN) as OhosHapContext | undefined;
        if (!hapContext) {
          return;
        }
        const buildMode = (hapContext.getBuildMode() || 'debug').trim().toLowerCase();
        if (buildMode !== 'release') {
          return;
        }
        const rawPubKeyHex = readEnvTrimmed('COHAVORA_OHOS_UPDATE_PUBLIC_KEY_HEX');
        if (rawPubKeyHex.length === 0) {
          if (isLocalUnsignedReleaseAllowed()) {
            return;
          }
          throw new Error(
            'OHOS release build requires valid 64-hex COHAVORA_OHOS_UPDATE_PUBLIC_KEY_HEX ' +
              '(or set COHAVORA_OHOS_ALLOW_LOCAL_UNSIGNED_RELEASE=1 for local obfuscation verification).'
          );
        }
        const validatedHex = validateUpdatePublicKeyHex(rawPubKeyHex);
        injectEntryUpdatePublicKeyMetadata(hapContext, validatedHex);
      });
    }
  };
}

export default {
  system: appTasks,
  plugins: [cohavoraReleaseConfigPlugin()]
};
