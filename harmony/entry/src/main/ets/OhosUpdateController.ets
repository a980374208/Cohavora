// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { bundleManager, common, wantConstant } from '@kit.AbilityKit';
import { util } from '@kit.ArkTS';
import { deviceInfo } from '@kit.BasicServicesKit';
import { fileIo as fs, fileUri } from '@kit.CoreFileKit';
import { rcp } from '@kit.RemoteCommunicationKit';
import {
  BusinessNativeBridge,
  CohavoraLogger,
  NativeHapVerifyResult,
  NativeOhosVerifiedManifest
} from 'core_kernel';
import {
  AppUpdateCheckPhase,
  AppUpdateInfo,
  AppUpdateUiState,
  createIdleAppUpdateUiState
} from 'core_model';
import { OhosFileExporter } from 'core_media';
import { ServiceEndpointEvaluation, ServiceEndpointPolicy } from 'core_network';
import { updateManager } from '@kit.AppGalleryKit';
import { EntryStrings } from './EntryStrings';

export const DEFAULT_UPDATE_PUBKEY_HEX: string = '';
const UPDATE_PUBKEY_METADATA_NAME: string = 'cohavora.update.ed25519PublicKeyHex';
const ZERO_PUBKEY_REGEX: RegExp = /^[0]+$/;
const HEX64_REGEX: RegExp = /^[0-9a-f]{64}$/i;
const MAX_UPDATE_ENVELOPE_BYTES: number = 96 * 1024;
const LOG_TAG: string = 'OhosUpdateController';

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
 * Checks AppGalleryKit updateManager & cohavora-server release manifests (Decision D2),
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
  private currentVersionCode: number = 0;
  private canInstallPredicate: () => boolean = () => true;

  public setCanInstallPredicate(predicate: () => boolean): void {
    this.canInstallPredicate = predicate;
  }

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

  private resolvePreferredAbi(): string {
    try {
      const raw: string = (deviceInfo.abiList ?? '').trim().toLowerCase();
      if (raw.length === 0) {
        return '';
      }
      const parts: Array<string> = raw.split(',');
      for (let i: number = 0; i < parts.length; i++) {
        const token: string = parts[i].trim();
        if (token === 'arm64-v8a' || token === 'x86_64') {
          return token;
        }
      }
      return parts[0].trim();
    } catch (_err) {
      return '';
    }
  }

  public async checkForUpdate(
    serverBaseUrl: string,
    currentVersionCode: number,
    publicKeyHex: string = DEFAULT_UPDATE_PUBKEY_HEX,
    context: common.UIAbilityContext | null = null,
    allowCleartext: boolean = false
  ): Promise<AppUpdateUiState> {
    this.allowCleartext = allowCleartext;
    this.currentVersionCode = currentVersionCode;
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
    const pkBytes: Uint8Array | null = resolvedKeyHex.length === 64 ? hexToBytes(resolvedKeyHex) : null;
    if (pkBytes === null || pkBytes.byteLength !== 32) {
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

    let expectedBundleName: string = '';
    let effectiveCurrentCode: number = currentVersionCode;
    try {
      const selfInfo = bundleManager.getBundleInfoForSelfSync(bundleManager.BundleFlag.GET_BUNDLE_INFO_DEFAULT);
      if (selfInfo.name !== undefined && selfInfo.name.length > 0) {
        expectedBundleName = selfInfo.name;
      }
      if (selfInfo.versionCode > effectiveCurrentCode) {
        effectiveCurrentCode = selfInfo.versionCode;
      }
    } catch (bErr) {
      CohavoraLogger.debug(LOG_TAG, 'checkForUpdate.bundleInfo', CohavoraLogger.formatSafeError(bErr as Object));
    }

    const session: rcp.Session = this.createSecuredRcpSession(6000, 6000);
    try {
      const url: string = `${baseEval.canonicalUrl}/updates/ohos/manifest.json`;
      const resp: rcp.Response = await session.get(url);
      if (resp.statusCode >= 300 && resp.statusCode < 400) {
        throw new Error('Update manifest redirect blocked');
      }
      if (resp.statusCode >= 200 && resp.statusCode < 300) {
        let rawBytes: Uint8Array;
        if (resp.body !== undefined && resp.body !== null) {
          rawBytes = new Uint8Array(resp.body);
        } else {
          const rawText: string = resp.toString() ?? '';
          if (rawText.length > MAX_UPDATE_ENVELOPE_BYTES) {
            throw new Error('Update manifest exceeds size limit');
          }
          rawBytes = new util.TextEncoder().encodeInto(rawText);
        }
        if (rawBytes.byteLength === 0 || rawBytes.byteLength > MAX_UPDATE_ENVELOPE_BYTES) {
          throw new Error('Update manifest exceeds size limit');
        }
        const allowDebugHttp: boolean = this.lastIsDebugBuild && allowCleartext;
        const verified: NativeOhosVerifiedManifest | null = BusinessNativeBridge.updateAuthenticateOhosManifest(
          rawBytes,
          pkBytes,
          expectedBundleName,
          this.resolvePreferredAbi(),
          effectiveCurrentCode,
          Math.floor(Date.now() / 1000),
          allowDebugHttp
        );
        if (verified === null) {
          throw new Error('Update manifest signature or schema verification failed');
        }
        const validatedMirrors: Array<string> = [];
        for (let i: number = 0; i < verified.urls.length; i++) {
          const dlEval: ServiceEndpointEvaluation = ServiceEndpointPolicy.evaluate(
            verified.urls[i],
            allowDebugHttp
          );
          if (dlEval.isRequestAllowed()) {
            validatedMirrors.push(dlEval.canonicalUrl);
          }
        }
        if (validatedMirrors.length === 0) {
          throw new Error('No permitted download URL in verified update manifest');
        }
        if (verified.sha256Hex.length !== 64 || verified.size <= 0) {
          throw new Error('Update manifest missing verified SHA-256 digest or size');
        }
        const info: AppUpdateInfo = {
          updateAvailable: verified.updateAvailable,
          forceUpdate: verified.forceUpdate,
          latestVersionName: verified.versionName,
          latestVersionCode: verified.versionCode,
          downloadUrl: validatedMirrors[0],
          mirrorUrls: validatedMirrors,
          sha256Hex: verified.sha256Hex,
          signerSha256: verified.signerSha256 ?? '',
          expectedSizeBytes: verified.size,
          bundleName: verified.bundleName,
          abi: verified.abi,
          releaseNotes: verified.releaseNotes,
          signatureVerified: true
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

  private async verifyHapArchiveIntegrityAsync(
    hapPath: string,
    info: AppUpdateInfo,
    debugBuild: boolean,
    generation: number
  ): Promise<void> {
    if (generation !== this.downloadGeneration) {
      throw new Error('Download cancelled');
    }
    const expectedSize: number = info.expectedSizeBytes ?? 0;
    if (!info.signatureVerified || info.sha256Hex.length !== 64 || expectedSize <= 0) {
      throw new Error('Update package metadata incomplete');
    }
    const st: fs.Stat = await fs.stat(hapPath);
    if (st.size !== expectedSize) {
      throw new Error(`HAP size mismatch (${st.size} != ${expectedSize})`);
    }
    const selfBundleInfo = bundleManager.getBundleInfoForSelfSync(bundleManager.BundleFlag.GET_BUNDLE_INFO_DEFAULT);
    const expectedBundleName: string = selfBundleInfo.name.length > 0
      ? selfBundleInfo.name
      : (info.bundleName ?? '');
    const minVersionCode: number = Math.max(this.currentVersionCode, selfBundleInfo.versionCode);
    const res: NativeHapVerifyResult = await BusinessNativeBridge.updateVerifyHapArchive(
      hapPath,
      expectedSize,
      info.sha256Hex,
      expectedBundleName,
      info.latestVersionName,
      info.latestVersionCode,
      minVersionCode,
      info.abi ?? '',
      !debugBuild,
      info.signerSha256 ?? ''
    );
    if (generation !== this.downloadGeneration) {
      throw new Error('Download cancelled');
    }
    if (!res.ok) {
      throw new Error(res.errorMessage.length > 0 ? res.errorMessage : 'HAP archive verification failed');
    }
  }

  public async startPrivateDownload(context: common.UIAbilityContext): Promise<void> {
    const info: AppUpdateInfo | null = this.state.info;
    if (info === null || info.downloadUrl.trim().length === 0) {
      return;
    }
    const debugBuild: boolean = this.isDebugBuild(context);
    this.lastIsDebugBuild = debugBuild;
    const expectedSize: number = info.expectedSizeBytes ?? 0;
    if (!info.signatureVerified || info.sha256Hex.length !== 64 || expectedSize <= 0) {
      this.emit({
        phase: AppUpdateCheckPhase.ERROR,
        info: info,
        errorMessage: 'Update package missing verified signature, size, or SHA-256 digest',
        lastCheckedAtMs: this.state.lastCheckedAtMs,
        downloadProgressPct: 0,
        downloadedFilePath: '',
        sourceLabel: 'private'
      });
      return;
    }

    const allowDebugHttp: boolean = debugBuild && this.allowCleartext;
    const rawCandidates: Array<string> = (info.mirrorUrls !== undefined && info.mirrorUrls.length > 0)
      ? info.mirrorUrls
      : [info.downloadUrl];
    const allowedUrls: Array<string> = [];
    let lastPolicyErr: string = 'Invalid download URL';
    for (let i: number = 0; i < rawCandidates.length; i++) {
      const dlEval: ServiceEndpointEvaluation = ServiceEndpointPolicy.evaluate(
        rawCandidates[i],
        allowDebugHttp
      );
      if (dlEval.isRequestAllowed()) {
        allowedUrls.push(dlEval.canonicalUrl);
      } else {
        lastPolicyErr = dlEval.getReason();
      }
    }
    if (allowedUrls.length === 0) {
      this.emit({
        phase: AppUpdateCheckPhase.ERROR,
        info: info,
        errorMessage: lastPolicyErr,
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

      let downloadError: Error | null = null;
      let downloadOk: boolean = false;
      for (let mIdx: number = 0; mIdx < allowedUrls.length; mIdx++) {
        if (generation !== this.downloadGeneration) {
          throw new Error('Download cancelled');
        }
        let sizeLimitExceeded: boolean = false;
        let mirrorSession: rcp.Session | null = null;
        try {
          try {
            await fs.unlink(destPath);
          } catch (_preRm) {
          }
          mirrorSession = this.createSecuredRcpSession(
            10000,
            60000,
            (totalSize: number, transferredSize: number) => {
              if (generation !== this.downloadGeneration || this.activeDownloadSession !== mirrorSession) {
                return;
              }
              if (transferredSize > expectedSize || (totalSize > 0 && totalSize !== expectedSize)) {
                sizeLimitExceeded = true;
                try {
                  mirrorSession?.cancel();
                } catch (_abortErr) {
                }
                return;
              }
              const denom: number = totalSize > 0 ? totalSize : expectedSize;
              const pct: number = denom > 0
                ? Math.min(99, Math.max(0, Math.round((transferredSize * 100) / denom)))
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
          this.activeDownloadSession = mirrorSession;
          const resp: rcp.Response = await mirrorSession.downloadToFile(allowedUrls[mIdx], {
            kind: 'file',
            file: destPath
          });
          if (generation !== this.downloadGeneration) throw new Error('Download cancelled');
          if (sizeLimitExceeded) {
            throw new Error('Update package exceeded manifest size limit');
          }
          if (resp.statusCode >= 300 && resp.statusCode < 400) {
            throw new Error('Update package download redirect blocked');
          }
          if (resp.statusCode < 200 || resp.statusCode >= 300) {
            throw new Error(`HTTP ${resp.statusCode}`);
          }
          await this.verifyHapArchiveIntegrityAsync(destPath, info, debugBuild, generation);
          downloadOk = true;
          break;
        } catch (mirrorErr) {
          downloadError = sizeLimitExceeded
            ? new Error('Update package exceeded manifest size limit')
            : (mirrorErr instanceof Error ? mirrorErr : new Error(String(mirrorErr)));
          if (generation !== this.downloadGeneration) {
            throw downloadError;
          }
          CohavoraLogger.warn(LOG_TAG, 'download.mirrorFailed', mirrorErr as Object);
        } finally {
          if (mirrorSession !== null) {
            if (this.activeDownloadSession === mirrorSession) {
              this.activeDownloadSession = null;
            }
            try {
              mirrorSession.close();
            } catch (dErr) {
              CohavoraLogger.debug(LOG_TAG, 'download.sessionClose', CohavoraLogger.formatSafeError(dErr as Object));
            }
          }
        }
      }
      if (!downloadOk) {
        throw downloadError !== null ? downloadError : new Error('Update download failed');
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
    }
  }

  public async triggerDownloadOrOpen(context: common.UIAbilityContext): Promise<void> {
    if (!this.canInstallPredicate()) {
      this.emit({
        phase: this.state.phase,
        info: this.state.info,
        errorMessage: EntryStrings.updateBlockedInMeeting(),
        lastCheckedAtMs: this.state.lastCheckedAtMs,
        downloadProgressPct: this.state.downloadProgressPct,
        downloadedFilePath: this.state.downloadedFilePath,
        sourceLabel: this.state.sourceLabel
      });
      return;
    }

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
      const debugBuild: boolean = this.isDebugBuild(context);
      try {
        await this.verifyHapArchiveIntegrityAsync(localPath, info, debugBuild, this.downloadGeneration);
      } catch (verifyErr) {
        CohavoraLogger.warn(LOG_TAG, 'preInstallVerifyFailed', verifyErr as Object);
        this.emit({
          phase: AppUpdateCheckPhase.ERROR,
          info: info,
          errorMessage: verifyErr instanceof Error ? verifyErr.message : String(verifyErr),
          lastCheckedAtMs: this.state.lastCheckedAtMs,
          downloadProgressPct: 0,
          downloadedFilePath: '',
          sourceLabel: 'private'
        });
        return;
      }

      try {
        const pkgUri: string = fileUri.getUriFromPath(localPath);
        await context.startAbility({
          action: 'ohos.want.action.viewData',
          uri: pkgUri,
          type: 'application/vnd.harmonyos.hap',
          flags: wantConstant.Flags.FLAG_AUTH_READ_URI_PERMISSION
        });
        if (!info.forceUpdate) {
          this.dismiss();
        }
        return;
      } catch (installErr) {
        CohavoraLogger.debug(
          LOG_TAG,
          'installAbility.fallbackToExport',
          CohavoraLogger.formatSafeError(installErr as Object)
        );
      }

      const saved: string = await OhosFileExporter.saveLocalFileWithPicker(
        context,
        localPath,
        `cohavora_${info.latestVersionName || info.latestVersionCode}.hap`
      );
      if (saved.length > 0) {
        if (!info.forceUpdate) {
          this.dismiss();
        } else {
          this.emit({
            phase: AppUpdateCheckPhase.READY_TO_INSTALL,
            info: info,
            errorMessage: EntryStrings.updateHapExportedHint(),
            lastCheckedAtMs: this.state.lastCheckedAtMs,
            downloadProgressPct: 100,
            downloadedFilePath: localPath,
            sourceLabel: 'private'
          });
        }
      }
      return;
    }

    if (info.downloadUrl.trim().length > 0 && info.signatureVerified && info.sha256Hex.length === 64 &&
      (info.expectedSizeBytes ?? 0) > 0) {
      await this.startPrivateDownload(context);
      return;
    }
  }
}
