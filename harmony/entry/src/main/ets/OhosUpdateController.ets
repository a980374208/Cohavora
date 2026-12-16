// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { bundleManager, common } from '@kit.AbilityKit';
import { JSON, util } from '@kit.ArkTS';
import { fileIo as fs } from '@kit.CoreFileKit';
import { cryptoFramework } from '@kit.CryptoArchitectureKit';
import { rcp } from '@kit.RemoteCommunicationKit';
import { BusinessNativeBridge, CohavoraLogger, NativeUpdateManifestInfo } from 'core_kernel';
import {
  AppUpdateCheckPhase,
  AppUpdateInfo,
  AppUpdateUiState,
  createIdleAppUpdateUiState
} from 'core_model';
import { OhosFileExporter } from 'core_media';
import { ServiceEndpointEvaluation, ServiceEndpointPolicy } from 'core_network';
import { updateManager } from '@kit.AppGalleryKit';

export const DEFAULT_UPDATE_PUBKEY_HEX: string = '';
const UPDATE_PUBKEY_METADATA_NAME: string = 'cohavora.update.ed25519PublicKeyHex';
const ZERO_PUBKEY_REGEX: RegExp = /^[0]+$/;
const HEX64_REGEX: RegExp = /^[0-9a-f]{64}$/i;
const SHA256_READ_CHUNK_BYTES: number = 64 * 1024;
const LOG_TAG: string = 'OhosUpdateController';

function bytesToHexLower(bytes: Uint8Array): string {
  const hexChars: string = '0123456789abcdef';
  let out: string = '';
  for (let i: number = 0; i < bytes.length; i++) {
    const b: number = bytes[i];
    out += hexChars.charAt((b >> 4) & 0x0F) + hexChars.charAt(b & 0x0F);
  }
  return out;
}

function hexToBytes(hex: string): Uint8Array | null {
  if (hex.length === 0 || (hex.length % 2) !== 0) {
    return null;
  }
  const out: Uint8Array = new Uint8Array(hex.length / 2);
  for (let i: number = 0; i < out.length; i++) {
    const byteVal: number = Number.parseInt(hex.substring(i * 2, i * 2 + 2), 16);
    if (Number.isNaN(byteVal)) {
      return null;
    }
    out[i] = byteVal;
  }
  return out;
}

/**
 * Checks AppGalleryKit updateManager & openmeeting-server release manifests (Decision D2),
 * verifying Ed25519 manifest envelopes via C++ BusinessNativeBridge + streaming private
 * HTTP downloads with progress, cancellation, SHA-256 verification, and export/install.
 */
export class OhosUpdateController {
  private state: AppUpdateUiState = createIdleAppUpdateUiState();
  private listeners: Array<(next: AppUpdateUiState) => void> = [];
  private activeDownloadSession: rcp.Session | null = null;
  private downloadGeneration: number = 0;
  private allowCleartext: boolean = false;
  private lastIsDebugBuild: boolean = false;

  public addListener(listener: (next: AppUpdateUiState) => void): void {
    this.listeners.push(listener);
  }

  public removeListener(listener: (next: AppUpdateUiState) => void): void {
    const idx: number = this.listeners.indexOf(listener);
    if (idx >= 0) {
      this.listeners.splice(idx, 1);
    }
  }

  public getState(): AppUpdateUiState {
    return this.state;
  }

  private emit(next: AppUpdateUiState): void {
    this.state = next;
    for (let i: number = 0; i < this.listeners.length; i++) {
      this.listeners[i](next);
    }
  }

  public dismiss(): void {
    if (this.state.info !== null && this.state.info.forceUpdate) {
      return;
    }
    this.cancelDownload();
    this.emit({
      phase: AppUpdateCheckPhase.IDLE,
      info: null,
      errorMessage: '',
      lastCheckedAtMs: this.state.lastCheckedAtMs,
      downloadProgressPct: 0,
      downloadedFilePath: '',
      sourceLabel: ''
    });
  }

  private isDebugBuild(context: common.UIAbilityContext | null): boolean {
    if (context !== null) {
      try {
        const appInfo = context.applicationInfo;
        if (appInfo !== undefined && (appInfo.debug === true || appInfo.appProvisionType === 'debug')) {
          return true;
        }
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'isDebugBuild.context', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    try {
      const bInfo = bundleManager.getBundleInfoForSelfSync(
        bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_APPLICATION
      );
      if (
        bInfo.appInfo !== undefined &&
        (bInfo.appInfo.debug === true || bInfo.appInfo.appProvisionType === 'debug')
      ) {
        return true;
      }
    } catch (bErr) {
      CohavoraLogger.debug(LOG_TAG, 'isDebugBuild.bundle', CohavoraLogger.formatSafeError(bErr as Object));
    }
    return false;
  }

  private normalizeValidPubkeyHex(candidate: string): string {
    const clean: string = candidate.trim();
    if (!HEX64_REGEX.test(clean) || ZERO_PUBKEY_REGEX.test(clean)) {
      return '';
    }
    return clean.toLowerCase();
  }

  private resolvePublicKeyHex(explicitKeyHex: string): string {
    const direct: string = this.normalizeValidPubkeyHex(explicitKeyHex);
    if (direct.length === 64) {
      return direct;
    }
    try {
      const bInfo = bundleManager.getBundleInfoForSelfSync(
        bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_HAP_MODULE |
        bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_APPLICATION |
        bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_METADATA
      );
      if (bInfo.hapModulesInfo !== undefined) {
        for (let i: number = 0; i < bInfo.hapModulesInfo.length; i++) {
          const modMeta = bInfo.hapModulesInfo[i].metadata;
          if (modMeta === undefined) {
            continue;
          }
          for (let j: number = 0; j < modMeta.length; j++) {
            if (modMeta[j].name === UPDATE_PUBKEY_METADATA_NAME) {
              const found: string = this.normalizeValidPubkeyHex(modMeta[j].value);
              if (found.length === 64) {
                return found;
              }
            }
          }
        }
      }
      if (bInfo.appInfo !== undefined && bInfo.appInfo.metadataArray !== undefined) {
        const appMetaGroups = bInfo.appInfo.metadataArray;
        for (let i: number = 0; i < appMetaGroups.length; i++) {
          const items = appMetaGroups[i].metadata;
          for (let j: number = 0; j < items.length; j++) {
            if (items[j].name === UPDATE_PUBKEY_METADATA_NAME) {
              const found: string = this.normalizeValidPubkeyHex(items[j].value);
              if (found.length === 64) {
                return found;
              }
            }
          }
        }
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'resolvePublicKeyHex', err as Object);
    }
    return '';
  }

  private createSecuredRcpSession(
    connectMs: number,
    transferMs: number,
    onProgress?: (totalSize: number, transferredSize: number) => void
  ): rcp.Session {
    const securityCfg: rcp.SecurityConfiguration = {
      tlsRange: { min: 'TlsV1.2', max: 'TlsV1.3' },
      remoteValidation: 'system'
    };
    const transferCfg: rcp.TransferConfiguration = {
      autoRedirect: false,
      timeout: {
        connectMs: connectMs,
        transferMs: transferMs
      }
    };
    const reqCfg: rcp.Configuration = {
      transfer: transferCfg,
      proxy: 'no-proxy',
      security: securityCfg
    };
    if (onProgress !== undefined) {
      reqCfg.tracing = {
        httpEventsHandler: {
          onDownloadProgress: onProgress
        }
      };
    }
    return rcp.createSession({ requestConfiguration: reqCfg });
  }

  private tryAuthenticateManifestJson(
    rawJson: string,
    publicKeyHex: string,
    isDebug: boolean
  ): string {
    let parsedObj: Record<string, Object> | null = null;
    try {
      parsedObj = JSON.parse(rawJson) as Record<string, Object>;
    } catch (pErr) {
      CohavoraLogger.warn(LOG_TAG, 'manifest.parseJson', pErr as Object);
      throw new Error('Malformed update manifest JSON');
    }
    if (parsedObj === null) {
      throw new Error('Malformed update manifest JSON');
    }
    const envHex = parsedObj['envelopeHex'];
    if (typeof envHex === 'string' && envHex.length > 0) {
      const pkBytes: Uint8Array | null = hexToBytes(publicKeyHex);
      const envBytes: Uint8Array | null = hexToBytes(envHex);
      if (pkBytes === null || envBytes === null) {
        throw new Error('Update manifest envelope key/encoding invalid');
      }
      const authBytes: Uint8Array | null = BusinessNativeBridge.updateManifestAuthenticate(
        envBytes,
        pkBytes
      );
      if (authBytes === null || authBytes.byteLength === 0) {
        throw new Error('Update manifest envelope authentication failed');
      }
      return util.TextDecoder.create('utf-8').decodeToString(authBytes);
    }
    if (!isDebug && publicKeyHex.length !== 64) {
      throw new Error('Missing update verification public key');
    }
    return rawJson;
  }

  public async checkForUpdate(
    serverBaseUrl: string,
    currentVersionCode: number,
    publicKeyHex: string = DEFAULT_UPDATE_PUBKEY_HEX,
    context: common.UIAbilityContext | null = null,
    allowCleartext: boolean = false
  ): Promise<AppUpdateUiState> {
    this.allowCleartext = allowCleartext;
    this.lastIsDebugBuild = this.isDebugBuild(context);

    this.emit({
      phase: AppUpdateCheckPhase.CHECKING,
      info: null,
      errorMessage: '',
      lastCheckedAtMs: Date.now(),
      downloadProgressPct: 0,
      downloadedFilePath: '',
      sourceLabel: ''
    });

    if (context !== null) {
      try {
        const agResult: updateManager.CheckUpdateResult = await updateManager.checkAppUpdate(context);
        if (agResult.updateAvailable === updateManager.UpdateAvailableCode.LATER_VERSION_EXIST) {
          const agInfo: AppUpdateInfo = {
            updateAvailable: true,
            forceUpdate: false,
            latestVersionName: agResult.versionName !== undefined ? agResult.versionName : 'AppGallery',
            latestVersionCode: agResult.versionCode !== undefined ? agResult.versionCode : currentVersionCode + 1,
            downloadUrl: '',
            sha256Hex: '',
            releaseNotes: 'AppGallery update available',
            signatureVerified: true
          };
          const agState: AppUpdateUiState = {
            phase: AppUpdateCheckPhase.AVAILABLE,
            info: agInfo,
            errorMessage: '',
            lastCheckedAtMs: Date.now(),
            downloadProgressPct: 0,
            downloadedFilePath: '',
            sourceLabel: 'appgallery'
          };
          this.emit(agState);
          return agState;
        }
      } catch (agErr) {
        // Unconfigured/sideloaded/non-AppGallery environment falls back cleanly to private manifest.
        CohavoraLogger.debug(LOG_TAG, 'appGalleryCheck.fallback', CohavoraLogger.formatSafeError(agErr as Object));
      }
    }

    const baseEval: ServiceEndpointEvaluation = ServiceEndpointPolicy.evaluate(serverBaseUrl, allowCleartext);
    if (!baseEval.isRequestAllowed()) {
      const errState: AppUpdateUiState = {
        phase: AppUpdateCheckPhase.ERROR,
        info: null,
        errorMessage: baseEval.getReason(),
        lastCheckedAtMs: Date.now(),
        downloadProgressPct: 0,
        downloadedFilePath: '',
        sourceLabel: ''
      };
      this.emit(errState);
      return errState;
    }

    const resolvedKeyHex: string = this.resolvePublicKeyHex(publicKeyHex);
    if (!this.lastIsDebugBuild && resolvedKeyHex.length !== 64) {
      const keyErrState: AppUpdateUiState = {
        phase: AppUpdateCheckPhase.ERROR,
        info: null,
        errorMessage: 'Update verification key is not configured',
        lastCheckedAtMs: Date.now(),
        downloadProgressPct: 0,
        downloadedFilePath: '',
        sourceLabel: 'private'
      };
      this.emit(keyErrState);
      return keyErrState;
    }

    const session: rcp.Session = this.createSecuredRcpSession(6000, 6000);
    try {
      const url: string = `${baseEval.canonicalUrl}/updates/ohos/manifest.json`;
      const resp: rcp.Response = await session.get(url);
      if (resp.statusCode >= 300 && resp.statusCode < 400) {
        throw new Error('Update manifest redirect blocked');
      }
      if (resp.statusCode >= 200 && resp.statusCode < 300) {
        const rawText: string = resp.toString() ?? '';
        const cleanManifest: string = this.tryAuthenticateManifestJson(
          rawText,
          resolvedKeyHex,
          this.lastIsDebugBuild
        );
        const verified: NativeUpdateManifestInfo = BusinessNativeBridge.updateManifestVerifyAndCompare(
          cleanManifest,
          resolvedKeyHex,
          currentVersionCode
        );
        if (!verified.signatureVerified) {
          throw new Error('Update manifest signature verification failed');
        }
        if (verified.downloadUrl.trim().length > 0) {
          const dlEval: ServiceEndpointEvaluation = ServiceEndpointPolicy.evaluate(
            verified.downloadUrl,
            allowCleartext
          );
          if (!dlEval.isRequestAllowed()) {
            throw new Error(dlEval.getReason());
          }
          if (!this.lastIsDebugBuild && verified.sha256Hex.length !== 64) {
            throw new Error('Update manifest missing SHA-256 digest');
          }
        }
        const info: AppUpdateInfo = {
          updateAvailable: verified.updateAvailable,
          forceUpdate: verified.forceUpdate,
          latestVersionName: verified.latestVersionName,
          latestVersionCode: verified.latestVersionCode,
          downloadUrl: verified.downloadUrl,
          sha256Hex: verified.sha256Hex,
          releaseNotes: verified.releaseNotes,
          signatureVerified: verified.signatureVerified
        };
        const doneState: AppUpdateUiState = {
          phase: verified.updateAvailable ? AppUpdateCheckPhase.AVAILABLE : AppUpdateCheckPhase.UP_TO_DATE,
          info: info,
          errorMessage: '',
          lastCheckedAtMs: Date.now(),
          downloadProgressPct: 0,
          downloadedFilePath: '',
          sourceLabel: 'private'
        };
        this.emit(doneState);
        return doneState;
      }
      const noManifest: AppUpdateUiState = {
        phase: AppUpdateCheckPhase.UP_TO_DATE,
        info: null,
        errorMessage: '',
        lastCheckedAtMs: Date.now(),
        downloadProgressPct: 0,
        downloadedFilePath: '',
        sourceLabel: 'private'
      };
      this.emit(noManifest);
      return noManifest;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'checkForUpdate', err as Object);
      const failState: AppUpdateUiState = {
        phase: AppUpdateCheckPhase.ERROR,
        info: null,
        errorMessage: err instanceof Error ? err.message : String(err),
        lastCheckedAtMs: Date.now(),
        downloadProgressPct: 0,
        downloadedFilePath: '',
        sourceLabel: ''
      };
      this.emit(failState);
      return failState;
    } finally {
      try {
        session.close();
      } catch (cErr) {
        CohavoraLogger.debug(LOG_TAG, 'checkForUpdate.sessionClose', CohavoraLogger.formatSafeError(cErr as Object));
      }
    }
  }

  public cancelDownload(): void {
    this.downloadGeneration++;
    const sess: rcp.Session | null = this.activeDownloadSession;
    this.activeDownloadSession = null;
    if (sess !== null) {
      try {
        sess.cancel();
      } catch (cErr) {
        CohavoraLogger.debug(LOG_TAG, 'cancelDownload.cancel', CohavoraLogger.formatSafeError(cErr as Object));
      }
      try {
        sess.close();
      } catch (closeErr) {
        CohavoraLogger.debug(LOG_TAG, 'cancelDownload.close', CohavoraLogger.formatSafeError(closeErr as Object));
      }
    }
    if (this.state.phase === AppUpdateCheckPhase.DOWNLOADING) {
      this.emit({
        phase: this.state.info !== null ? AppUpdateCheckPhase.AVAILABLE : AppUpdateCheckPhase.IDLE,
        info: this.state.info,
        errorMessage: '',
        lastCheckedAtMs: this.state.lastCheckedAtMs,
        downloadProgressPct: 0,
        downloadedFilePath: '',
        sourceLabel: this.state.sourceLabel
      });
    }
  }

  private async computeFileSha256HexAsync(filePath: string, generation: number): Promise<string> {
    const md: cryptoFramework.Md = cryptoFramework.createMd('SHA256');
    const file: fs.File = await fs.open(filePath, fs.OpenMode.READ_ONLY);
    try {
      const readBuf: ArrayBuffer = new ArrayBuffer(SHA256_READ_CHUNK_BYTES);
      while (true) {
        if (generation !== this.downloadGeneration) {
          throw new Error('Download cancelled');
        }
        const bytesRead: number = await fs.read(file.fd, readBuf);
        if (bytesRead <= 0) {
          break;
        }
        const chunkView: Uint8Array = new Uint8Array(readBuf, 0, bytesRead);
        await md.update({ data: chunkView });
      }
      const digestBlob: cryptoFramework.DataBlob = await md.digest();
      return bytesToHexLower(digestBlob.data);
    } finally {
      try {
        await fs.close(file);
      } catch (closeErr) {
        CohavoraLogger.warn(LOG_TAG, 'computeSha256.close', closeErr as Object);
      }
    }
  }

  public async startPrivateDownload(context: common.UIAbilityContext): Promise<void> {
    const info: AppUpdateInfo | null = this.state.info;
    if (info === null || info.downloadUrl.trim().length === 0) {
      return;
    }
    const debugBuild: boolean = this.isDebugBuild(context);
    this.lastIsDebugBuild = debugBuild;
    if (!info.signatureVerified || (!debugBuild && info.sha256Hex.length !== 64)) {
      this.emit({
        phase: AppUpdateCheckPhase.ERROR,
        info: info,
        errorMessage: 'Update package missing verified signature or SHA-256 digest',
        lastCheckedAtMs: this.state.lastCheckedAtMs,
        downloadProgressPct: 0,
        downloadedFilePath: '',
        sourceLabel: 'private'
      });
      return;
    }

    const dlEval: ServiceEndpointEvaluation = ServiceEndpointPolicy.evaluate(
      info.downloadUrl,
      this.allowCleartext
    );
    if (!dlEval.isRequestAllowed()) {
      this.emit({
        phase: AppUpdateCheckPhase.ERROR,
        info: info,
        errorMessage: dlEval.getReason(),
        lastCheckedAtMs: this.state.lastCheckedAtMs,
        downloadProgressPct: 0,
        downloadedFilePath: '',
        sourceLabel: 'private'
      });
      return;
    }

    const generation: number = this.downloadGeneration + 1;
    this.cancelDownload();
    if (generation !== this.downloadGeneration) return;

    const destPath: string = `${context.cacheDir}/cohavora_update_${info.latestVersionCode}_${generation}.hap`;
    try {
      await fs.unlink(destPath);
    } catch (uPreErr) {
      CohavoraLogger.debug(LOG_TAG, 'download.preClean', CohavoraLogger.formatSafeError(uPreErr as Object));
    }

    if (generation !== this.downloadGeneration) return;
    let lastPct: number = -1;
    const session: rcp.Session = this.createSecuredRcpSession(
      10000,
      60000,
      (totalSize: number, transferredSize: number) => {
        if (generation !== this.downloadGeneration || this.activeDownloadSession === null) {
          return;
        }
        const pct: number = totalSize > 0
          ? Math.min(99, Math.max(0, Math.round((transferredSize * 100) / totalSize)))
          : 0;
        if (pct !== lastPct) {
          lastPct = pct;
          this.emit({
            phase: AppUpdateCheckPhase.DOWNLOADING,
            info: info,
            errorMessage: '',
            lastCheckedAtMs: this.state.lastCheckedAtMs,
            downloadProgressPct: pct,
            downloadedFilePath: '',
            sourceLabel: 'private'
          });
        }
      }
    );
    this.activeDownloadSession = session;

    try {
      this.emit({
        phase: AppUpdateCheckPhase.DOWNLOADING,
        info: info,
        errorMessage: '',
        lastCheckedAtMs: this.state.lastCheckedAtMs,
        downloadProgressPct: 0,
        downloadedFilePath: '',
        sourceLabel: 'private'
      });

      if (generation !== this.downloadGeneration) return;
      const resp: rcp.Response = await session.downloadToFile(dlEval.canonicalUrl, {
        kind: 'file',
        file: destPath
      });

      if (generation !== this.downloadGeneration) throw new Error('Download cancelled');
      if (resp.statusCode >= 300 && resp.statusCode < 400) {
        throw new Error('Update package download redirect blocked');
      }
      if (resp.statusCode < 200 || resp.statusCode >= 300) {
        throw new Error(`HTTP ${resp.statusCode}`);
      }

      const actualHex: string = await this.computeFileSha256HexAsync(destPath, generation);
      if (generation !== this.downloadGeneration) throw new Error('Download cancelled');
      if (
        (info.sha256Hex.length === 64 || !debugBuild) &&
        actualHex !== info.sha256Hex.toLowerCase()
      ) {
        throw new Error('SHA-256 verification failed');
      }

      this.emit({
        phase: AppUpdateCheckPhase.READY_TO_INSTALL,
        info: info,
        errorMessage: '',
        lastCheckedAtMs: this.state.lastCheckedAtMs,
        downloadProgressPct: 100,
        downloadedFilePath: destPath,
        sourceLabel: 'private'
      });
    } catch (err) {
      if (generation === this.downloadGeneration) {
        CohavoraLogger.warn(LOG_TAG, 'startPrivateDownload', err as Object);
      }
      try {
        await fs.unlink(destPath);
      } catch (uErr) {
        CohavoraLogger.debug(LOG_TAG, 'download.failUnlink', CohavoraLogger.formatSafeError(uErr as Object));
      }
      if (generation === this.downloadGeneration) {
        this.emit({
          phase: AppUpdateCheckPhase.ERROR,
          info: info,
          errorMessage: err instanceof Error ? err.message : String(err),
          lastCheckedAtMs: this.state.lastCheckedAtMs,
          downloadProgressPct: 0,
          downloadedFilePath: '',
          sourceLabel: 'private'
        });
      }
    } finally {
      if (this.activeDownloadSession === session) {
        this.activeDownloadSession = null;
        try {
          session.close();
        } catch (dErr) {
          CohavoraLogger.debug(LOG_TAG, 'download.sessionClose', CohavoraLogger.formatSafeError(dErr as Object));
        }
      }
    }
  }

  public async triggerDownloadOrOpen(context: common.UIAbilityContext): Promise<void> {
    if (this.state.sourceLabel === 'appgallery') {
      try {
        await updateManager.showUpdateDialog(context);
        return;
      } catch (agErr) {
        CohavoraLogger.warn(LOG_TAG, 'appGallery.showUpdateDialog', agErr as Object);
      }
    }

    const info: AppUpdateInfo | null = this.state.info;
    if (info === null) {
      return;
    }
    const localPath: string = this.state.downloadedFilePath ?? '';
    if (this.state.phase === AppUpdateCheckPhase.READY_TO_INSTALL && localPath.length > 0) {
      const saved: string = await OhosFileExporter.saveLocalFileWithPicker(
        context,
        localPath,
        `cohavora_${info.latestVersionName || info.latestVersionCode}.hap`
      );
      if (saved.length > 0 && !info.forceUpdate) {
        this.dismiss();
      }
      return;
    }

    if (info.downloadUrl.trim().length > 0) {
      if (info.downloadUrl.toLowerCase().endsWith('.hap') || info.sha256Hex.length === 64) {
        await this.startPrivateDownload(context);
        return;
      }
      try {
        await context.startAbility({
          action: 'ohos.want.action.viewData',
          entities: ['entity.system.browsable'],
          uri: info.downloadUrl
        });
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'triggerDownloadOrOpen.startAbility', err as Object);
      }
      if (!info.forceUpdate) {
        this.dismiss();
      }
    }
  }
}
