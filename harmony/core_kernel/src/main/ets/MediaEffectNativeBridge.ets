// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  CohavoraOhosNapiModule,
  RawNapiAudioUplinkDiagnosticsResult,
  RawNapiMediaPackImportResult,
  RawNapiMediaStringResult,
  RawNapiPlatform3aDirectiveResult
} from 'libcohavora_ohos_napi.so';
import { KernelNativeBridge } from './KernelNativeBridge';
import { CohavoraNativeAbiError } from './NativeAbiContract';

export enum AudioNsMode {
  OFF = 0,
  STANDARD = 1,
  AI_ENHANCED = 2
}

export enum AudioNsBackend {
  DISABLED = 0,
  WEBRTC_HIGH = 1,
  WEBRTC_FALLBACK = 2,
  AI_PLUGIN = 3
}

export interface NativePlatform3aDirective {
  keepPlatformAec: boolean;
  disablePlatformNs: boolean;
  keepPlatformAgc: boolean;
}

export interface NativeAudioUplinkDiagnostics {
  activeNsBackend: number;
  framesProcessed: number;
  framesFailed: number;
  framesBypassed: number;
  lockWaitP50Us: number;
  lockWaitP99Us: number;
  lockWaitMaxUs: number;
  frameTimeP50Us: number;
  frameTimeP99Us: number;
  frameTimeMaxUs: number;
  auxSinkP50Us: number;
  auxSinkP99Us: number;
  auxSinkMaxUs: number;
  pluginErrors: number;
  pluginFaulted: boolean;
}

/**
 * Fail-fast ArkTS -> NAPI bridge for src/kernel_c/cohavora_media_effect_c.h.
 */
export class MediaEffectNativeBridge {
  private static mod(op: string): CohavoraOhosNapiModule {
    return KernelNativeBridge.requireNativeModule(op);
  }

  private static resolveRuntimeExt(op: string): Object {
    const runtimeHandle: number = KernelNativeBridge.ensureRuntimeInitialized();
    return KernelNativeBridge.resolveExternalHandle(op, runtimeHandle);
  }

  private static assertStatus(op: string, status: number): void {
    if (status !== 0) {
      throw new CohavoraNativeAbiError(op, `Native media effect call failed with status=${status}`, status);
    }
  }

  public static registerPackDir(dirPath: string): void {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('mediaPluginRegisterPackDir');
    const rc: number = MediaEffectNativeBridge
      .mod('mediaPluginRegisterPackDir')
      .mediaPluginRegisterPackDir(runtimeExt, dirPath);
    MediaEffectNativeBridge.assertStatus('mediaPluginRegisterPackDir', rc);
  }

  public static importChvpack(chvpackPath: string, requireE2eeSignature: boolean): string {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('mediaPluginImportChvpack');
    const res: RawNapiMediaPackImportResult = MediaEffectNativeBridge
      .mod('mediaPluginImportChvpack')
      .mediaPluginImportChvpack(runtimeExt, chvpackPath, requireE2eeSignature);
    MediaEffectNativeBridge.assertStatus('mediaPluginImportChvpack', res.status);
    return res.packId;
  }

  public static listCatalogJson(): string {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('mediaPluginListCatalogJson');
    const res: RawNapiMediaStringResult = MediaEffectNativeBridge
      .mod('mediaPluginListCatalogJson')
      .mediaPluginListCatalogJson(runtimeExt);
    MediaEffectNativeBridge.assertStatus('mediaPluginListCatalogJson', res.status);
    return res.value;
  }

  public static getSchemaJson(pluginId: string): string {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('mediaPluginGetSchemaJson');
    const res: RawNapiMediaStringResult = MediaEffectNativeBridge
      .mod('mediaPluginGetSchemaJson')
      .mediaPluginGetSchemaJson(runtimeExt, pluginId);
    MediaEffectNativeBridge.assertStatus('mediaPluginGetSchemaJson', res.status);
    return res.value;
  }

  public static setPluginActive(pluginId: string, active: boolean, e2eeRequired: boolean): void {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('mediaPluginSetActive');
    const rc: number = MediaEffectNativeBridge
      .mod('mediaPluginSetActive')
      .mediaPluginSetActive(runtimeExt, pluginId, active, e2eeRequired);
    MediaEffectNativeBridge.assertStatus('mediaPluginSetActive', rc);
  }

  public static setE2eeRequired(e2eeRequired: boolean): void {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('mediaPluginSetE2eeRequired');
    const rc: number = MediaEffectNativeBridge
      .mod('mediaPluginSetE2eeRequired')
      .mediaPluginSetE2eeRequired(runtimeExt, e2eeRequired);
    MediaEffectNativeBridge.assertStatus('mediaPluginSetE2eeRequired', rc);
  }

  public static setVideoEffectConfigJson(configJson: string): void {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('videoEffectSetConfigJson');
    const rc: number = MediaEffectNativeBridge
      .mod('videoEffectSetConfigJson')
      .videoEffectSetConfigJson(runtimeExt, configJson);
    MediaEffectNativeBridge.assertStatus('videoEffectSetConfigJson', rc);
  }

  public static getVideoEffectConfigJson(): string {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('videoEffectGetConfigJson');
    const res: RawNapiMediaStringResult = MediaEffectNativeBridge
      .mod('videoEffectGetConfigJson')
      .videoEffectGetConfigJson(runtimeExt);
    MediaEffectNativeBridge.assertStatus('videoEffectGetConfigJson', res.status);
    return res.value;
  }

  public static attachVideoEffectSource(videoSourceHandle: number): void {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('videoEffectAttachSource.runtime');
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('videoEffectAttachSource.source', videoSourceHandle);
    const rc: number = MediaEffectNativeBridge
      .mod('videoEffectAttachSource')
      .videoEffectAttachSource(runtimeExt, srcExt);
    MediaEffectNativeBridge.assertStatus('videoEffectAttachSource', rc);
  }

  public static detachVideoEffectSource(videoSourceHandle: number): void {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('videoEffectDetachSource.runtime');
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('videoEffectDetachSource.source', videoSourceHandle);
    const rc: number = MediaEffectNativeBridge
      .mod('videoEffectDetachSource')
      .videoEffectDetachSource(runtimeExt, srcExt);
    MediaEffectNativeBridge.assertStatus('videoEffectDetachSource', rc);
  }

  public static configurePackDownload(
    packId: string,
    downloadUrl: string,
    destChvpackPath: string
  ): void {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('mediaPluginConfigurePackDownload');
    const rc: number = MediaEffectNativeBridge
      .mod('mediaPluginConfigurePackDownload')
      .mediaPluginConfigurePackDownload(runtimeExt, packId, downloadUrl, destChvpackPath);
    MediaEffectNativeBridge.assertStatus('mediaPluginConfigurePackDownload', rc);
  }

  public static triggerPackDownload(packId: string = ''): void {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('mediaPluginTriggerPackDownload');
    const rc: number = MediaEffectNativeBridge
      .mod('mediaPluginTriggerPackDownload')
      .mediaPluginTriggerPackDownload(runtimeExt, packId);
    MediaEffectNativeBridge.assertStatus('mediaPluginTriggerPackDownload', rc);
  }

  public static setPackDownloadHandler(
    handler: ((requestId: number, downloadUrl: string, destPath: string) => void) | null
  ): void {
    const rc: number = MediaEffectNativeBridge
      .mod('mediaPluginSetPackDownloadHandler')
      .mediaPluginSetPackDownloadHandler(handler);
    MediaEffectNativeBridge.assertStatus('mediaPluginSetPackDownloadHandler', rc);
  }

  public static isPackDownloadCancelled(requestId: number): boolean {
    return MediaEffectNativeBridge
      .mod('mediaPluginIsPackDownloadCancelled')
      .mediaPluginIsPackDownloadCancelled(requestId);
  }

  public static completePackDownload(
    requestId: number,
    ok: boolean,
    errorMessage: string = ''
  ): void {
    MediaEffectNativeBridge
      .mod('mediaPluginCompletePackDownload')
      .mediaPluginCompletePackDownload(requestId, ok, errorMessage);
  }

  public static setVideoEffectBackgroundRgba(
    rgba: ArrayBuffer | null,
    width: number,
    height: number,
    strideBytes: number,
    sourceKey: string = ''
  ): void {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('videoEffectSetBackgroundRgba');
    const rc: number = MediaEffectNativeBridge
      .mod('videoEffectSetBackgroundRgba')
      .videoEffectSetBackgroundRgba(runtimeExt, rgba, width, height, strideBytes, sourceKey);
    MediaEffectNativeBridge.assertStatus('videoEffectSetBackgroundRgba', rc);
  }

  public static setVideoEffectLutRgba(
    rgba: ArrayBuffer | null,
    width: number,
    height: number,
    strideBytes: number
  ): void {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('videoEffectSetLutRgba');
    const rc: number = MediaEffectNativeBridge
      .mod('videoEffectSetLutRgba')
      .videoEffectSetLutRgba(runtimeExt, rgba, width, height, strideBytes);
    MediaEffectNativeBridge.assertStatus('videoEffectSetLutRgba', rc);
  }

  public static getVideoEffectDiagnosticsJson(): string {
    const runtimeExt: Object = MediaEffectNativeBridge.resolveRuntimeExt('videoEffectGetDiagnosticsJson');
    const res: RawNapiMediaStringResult = MediaEffectNativeBridge
      .mod('videoEffectGetDiagnosticsJson')
      .videoEffectGetDiagnosticsJson(runtimeExt);
    MediaEffectNativeBridge.assertStatus('videoEffectGetDiagnosticsJson', res.status);
    return res.value;
  }

  public static setAudioDenoiseMode(
    audioSourceHandle: number,
    mode: AudioNsMode,
    pluginId: string = '',
    optionsJson: string = '{}'
  ): void {
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('audioDenoiseSetMode.source', audioSourceHandle);
    const rc: number = MediaEffectNativeBridge
      .mod('audioDenoiseSetMode')
      .audioDenoiseSetMode(srcExt, mode, pluginId, optionsJson);
    MediaEffectNativeBridge.assertStatus('audioDenoiseSetMode', rc);
  }

  public static getAudio3aDirective(audioSourceHandle: number): NativePlatform3aDirective {
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('audioDenoiseGet3aDirective.source', audioSourceHandle);
    const res: RawNapiPlatform3aDirectiveResult = MediaEffectNativeBridge
      .mod('audioDenoiseGet3aDirective')
      .audioDenoiseGet3aDirective(srcExt);
    MediaEffectNativeBridge.assertStatus('audioDenoiseGet3aDirective', res.status);
    return {
      keepPlatformAec: res.keepPlatformAec,
      disablePlatformNs: res.disablePlatformNs,
      keepPlatformAgc: res.keepPlatformAgc
    };
  }

  public static getAudioDiagnostics(audioSourceHandle: number): NativeAudioUplinkDiagnostics {
    const srcExt: Object = KernelNativeBridge.resolveExternalHandle('audioSourceGetDiagnostics.source', audioSourceHandle);
    const res: RawNapiAudioUplinkDiagnosticsResult = MediaEffectNativeBridge
      .mod('audioSourceGetDiagnostics')
      .audioSourceGetDiagnostics(srcExt);
    MediaEffectNativeBridge.assertStatus('audioSourceGetDiagnostics', res.status);
    return {
      activeNsBackend: res.activeNsBackend,
      framesProcessed: res.framesProcessed,
      framesFailed: res.framesFailed,
      framesBypassed: res.framesBypassed,
      lockWaitP50Us: res.lockWaitP50Us,
      lockWaitP99Us: res.lockWaitP99Us,
      lockWaitMaxUs: res.lockWaitMaxUs,
      frameTimeP50Us: res.frameTimeP50Us,
      frameTimeP99Us: res.frameTimeP99Us,
      frameTimeMaxUs: res.frameTimeMaxUs,
      auxSinkP50Us: res.auxSinkP50Us,
      auxSinkP99Us: res.auxSinkP99Us,
      auxSinkMaxUs: res.auxSinkMaxUs,
      pluginErrors: res.pluginErrors,
      pluginFaulted: res.pluginFaulted
    };
  }
}
