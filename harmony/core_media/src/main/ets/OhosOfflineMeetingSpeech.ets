// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { util } from '@kit.ArkTS';
import { fileIo } from '@kit.CoreFileKit';
import { CohavoraLogger, KernelNativeBridge, NativeOfflineAsrCallback } from 'core_kernel';

const LOG_TAG: string = 'OhosOfflineSpeech';

const ASR_MODEL_ASSET_DIR: string = 'meeting-asr';
const ASR_MODEL_SUBDIR: string = 'model';
const ASR_NO_BACKUP_DIR: string = 'no_backup';
const ASR_READY_MARKER: string = '.cohavora_asr.ok';
const ASR_READY_CONTENT: string = 'complete-v2\n';
const ASR_VERSION_MARKER: string = '.installed_version';
const ASR_VERSION_ID_REGEX: RegExp = /^[a-zA-Z0-9_-]{1,64}$/;

export type OfflineSpeechReadyCallback = (ready: boolean, statusText: string) => void;

export interface OfflineAsrCaptionEvent {
  speakerIdentity: string;
  trackSid: string;
  segmentId: string;
  text: string;
  language: string;
  isFinal: boolean;
}

/**
 * 8-way concurrent offline ASR engine wrapper backed by src/kernel_ohos_napi/offline_asr_napi.cpp.
 * Reads version from rawfile/meeting-asr/id and atomically extracts bundled models into
 * ${filesDir}/no_backup/meeting-asr/<version>, cleaning stale versions on version change.
 */
export class OhosOfflineMeetingSpeech {
  private static provisionChain: Promise<void> = Promise.resolve();

  private static enqueueProvision<T>(op: () => Promise<T>): Promise<T> {
    const runPromise: Promise<T> = OhosOfflineMeetingSpeech.provisionChain.then(op, op);
    OhosOfflineMeetingSpeech.provisionChain = runPromise.then((): void => {}, (): void => {});
    return runPromise;
  }

  private nativeHandle: number = 0;
  private running: boolean = false;
  private activeSessionSeq: number = 0;
  private cachedModelDir: string = '';
  private cachedVersion: string = '';

  public static isBackendAvailable(): boolean {
    try {
      return KernelNativeBridge.offlineAsrIsBackendAvailable();
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'isBackendAvailable', CohavoraLogger.formatSafeError(err as Object));
      return false;
    }
  }

  public static async isModelAssetAvailable(context: common.Context): Promise<boolean> {
    const version: string = await OhosOfflineMeetingSpeech.readBundledVersionIdAsync(context);
    return version.length > 0;
  }

  public isRunning(): boolean {
    return this.running && this.nativeHandle > 0;
  }

  public getHandle(): number {
    return this.nativeHandle;
  }

  public async ensureModelDir(context: common.Context): Promise<string> {
    return OhosOfflineMeetingSpeech.enqueueProvision(async (): Promise<string> => {
      const version: string = await OhosOfflineMeetingSpeech.readBundledVersionIdAsync(context);
      const baseRoot: string = `${context.filesDir}/${ASR_NO_BACKUP_DIR}/${ASR_MODEL_ASSET_DIR}`;

      if (version.length === 0) {
        return '';
      }

      const finalDir: string = `${baseRoot}/${version}`;
      if (
        await OhosOfflineMeetingSpeech.hasReadyMarkerAsync(finalDir) &&
        await OhosOfflineMeetingSpeech.matchesInstalledVersionAsync(baseRoot, finalDir, version)
      ) {
        if (this.cachedVersion === version && this.cachedModelDir === finalDir) return finalDir;
        await OhosOfflineMeetingSpeech.cleanStaleVersionEntriesAsync(baseRoot, version);
        this.cachedModelDir = finalDir;
        this.cachedVersion = version;
        return finalDir;
      }

      let rawSourcePath: string = ASR_MODEL_ASSET_DIR;
      let skipMetadataFiles: boolean = true;
      try {
        const modelEntries: Array<string> = await context.resourceManager.getRawFileList(
          `${ASR_MODEL_ASSET_DIR}/${ASR_MODEL_SUBDIR}`
        );
        if (modelEntries.length > 0) {
          rawSourcePath = `${ASR_MODEL_ASSET_DIR}/${ASR_MODEL_SUBDIR}`;
          skipMetadataFiles = false;
        }
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'ensureModelDir.probeSubdir', CohavoraLogger.formatSafeError(err as Object));
        rawSourcePath = ASR_MODEL_ASSET_DIR;
      }

      let sourceEntries: Array<string> = [];
      try {
        sourceEntries = await context.resourceManager.getRawFileList(rawSourcePath);
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'ensureModelDir.listRawFiles', err as Object);
        return '';
      }
      if (sourceEntries.length === 0) {
        return '';
      }

      const stagingDir: string = `${baseRoot}/unpack-${version}.${Date.now()}`;
      try {
        await OhosOfflineMeetingSpeech.ensureDirectoryAsync(baseRoot);
        await OhosOfflineMeetingSpeech.cleanStaleVersionEntriesAsync(baseRoot, '');
        await OhosOfflineMeetingSpeech.removeRecursiveAsync(stagingDir);
        await OhosOfflineMeetingSpeech.ensureDirectoryAsync(stagingDir);

        const copied: boolean = await OhosOfflineMeetingSpeech.copyRawDirRecursive(
          context,
          rawSourcePath,
          stagingDir,
          skipMetadataFiles
        );
        if (!copied || !await OhosOfflineMeetingSpeech.hasRequiredAssetsAsync(stagingDir)) {
          await OhosOfflineMeetingSpeech.removeRecursiveAsync(stagingDir);
          return '';
        }

        await OhosOfflineMeetingSpeech.writeTextFileAsync(`${stagingDir}/${ASR_VERSION_MARKER}`, `${version}\n`);
        await OhosOfflineMeetingSpeech.writeTextFileAsync(`${stagingDir}/${ASR_READY_MARKER}`, ASR_READY_CONTENT);
        await OhosOfflineMeetingSpeech.removeRecursiveAsync(finalDir);
        await fileIo.rename(stagingDir, finalDir);
        await OhosOfflineMeetingSpeech.writeTextFileAsync(`${baseRoot}/${ASR_VERSION_MARKER}`, `${version}\n`);
        await OhosOfflineMeetingSpeech.cleanStaleVersionEntriesAsync(baseRoot, version);

        if (await OhosOfflineMeetingSpeech.hasReadyMarkerAsync(finalDir)) {
          this.cachedModelDir = finalDir;
          this.cachedVersion = version;
          return finalDir;
        }
      } catch (err) {
        CohavoraLogger.warn(LOG_TAG, 'ensureModelDir.unpack', err as Object);
        await OhosOfflineMeetingSpeech.removeRecursiveAsync(stagingDir);
      }
      return '';
    });
  }

  public async start(
    context: common.Context,
    language: 'zh' | 'en',
    onCaption: (ev: OfflineAsrCaptionEvent) => void,
    onReady?: OfflineSpeechReadyCallback
  ): Promise<boolean> {
    this.stop();
    this.activeSessionSeq += 1;
    const mySeq: number = this.activeSessionSeq;

    if (!OhosOfflineMeetingSpeech.isBackendAvailable()) {
      onReady?.(false, '');
      return false;
    }

    const modelDir: string = await this.ensureModelDir(context);
    if (mySeq !== this.activeSessionSeq) {
      return false;
    }
    if (modelDir.length === 0) {
      onReady?.(false, '');
      return false;
    }

    const cb: NativeOfflineAsrCallback = (
      speaker: string,
      track: string,
      segmentId: string,
      text: string,
      lang: string,
      isFinal: boolean
    ): void => {
      if (!this.running || mySeq !== this.activeSessionSeq) {
        return;
      }
      onCaption({
        speakerIdentity: speaker,
        trackSid: track,
        segmentId: segmentId,
        text: text,
        language: lang,
        isFinal: isFinal
      });
    };

    let handle: number = 0;
    try {
      handle = await KernelNativeBridge.offlineAsrCreateReady(modelDir, language, cb);
    } catch (err) {
      if (mySeq !== this.activeSessionSeq) return false;
      CohavoraLogger.warn(LOG_TAG, 'start.offlineAsrCreateReady', err as Object);
    }
    if (mySeq !== this.activeSessionSeq) {
      this.releaseHandle(handle);
      return false;
    }
    if (handle <= 0) {
      await OhosOfflineMeetingSpeech.enqueueProvision(async (): Promise<void> => {
        if (mySeq !== this.activeSessionSeq || this.cachedModelDir !== modelDir) return;
        this.cachedModelDir = '';
        this.cachedVersion = '';
        await OhosOfflineMeetingSpeech.removeRecursiveAsync(`${modelDir}/${ASR_READY_MARKER}`);
      });
      if (mySeq !== this.activeSessionSeq) return false;
      onReady?.(false, '');
      return false;
    }
    this.nativeHandle = handle;
    this.running = true;
    onReady?.(true, modelDir);
    return true;
  }

  public offerPcm(
    speakerIdentity: string,
    trackSid: string,
    pcmBuffer: ArrayBuffer,
    sampleRate: number,
    channels: number
  ): boolean {
    if (!this.running || this.nativeHandle <= 0 || pcmBuffer.byteLength === 0) {
      return false;
    }
    try {
      return KernelNativeBridge.offlineAsrOfferPcm(
        this.nativeHandle,
        speakerIdentity,
        trackSid,
        pcmBuffer,
        sampleRate,
        channels
      );
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'offerPcm', CohavoraLogger.formatSafeError(err as Object));
      return false;
    }
  }

  public stop(): void {
    this.activeSessionSeq += 1;
    this.running = false;
    const h: number = this.nativeHandle;
    this.nativeHandle = 0;
    this.releaseHandle(h);
  }

  private releaseHandle(h: number): void {
    if (h > 0) {
      try {
        KernelNativeBridge.offlineAsrDestroy(h);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stop.destroy', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  private static async readBundledVersionIdAsync(context: common.Context): Promise<string> {
    try {
      const rawBytes: Uint8Array = await context.resourceManager.getRawFileContent(`${ASR_MODEL_ASSET_DIR}/id`);
      const decoder: util.TextDecoder = util.TextDecoder.create('utf-8');
      const fullText: string = decoder.decodeToString(rawBytes);
      const firstLine: string = fullText.split(/\r?\n/)[0].trim();
      if (!ASR_VERSION_ID_REGEX.test(firstLine)) {
        return '';
      }
      return firstLine;
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'readBundledVersionId', CohavoraLogger.formatSafeError(err as Object));
      return '';
    }
  }

  private static async matchesInstalledVersionAsync(
    baseRoot: string,
    finalDir: string,
    expectedVersion: string
  ): Promise<boolean> {
    const dirMarker: string = (await OhosOfflineMeetingSpeech.readTextFileAsync(`${finalDir}/${ASR_VERSION_MARKER}`)).trim();
    if (dirMarker !== expectedVersion) {
      return false;
    }
    const rootMarker: string = (await OhosOfflineMeetingSpeech.readTextFileAsync(`${baseRoot}/${ASR_VERSION_MARKER}`)).trim();
    return rootMarker === '' || rootMarker === expectedVersion;
  }

  private static async cleanStaleVersionEntriesAsync(
    baseRoot: string,
    keepVersion: string
  ): Promise<void> {
    try {
      if (!(await fileIo.access(baseRoot))) {
        return;
      }
      const children: Array<string> = await fileIo.listFile(baseRoot);
      for (let i: number = 0; i < children.length; i++) {
        const entry: string = children[i];
        if (entry === '.' || entry === '..') {
          continue;
        }
        if (keepVersion.length > 0 && (entry === keepVersion || entry === ASR_VERSION_MARKER)) {
          continue;
        }
        await OhosOfflineMeetingSpeech.removeRecursiveAsync(`${baseRoot}/${entry}`);
      }
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'cleanStaleVersionEntries', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  private static async readTextFileAsync(filePath: string): Promise<string> {
    let fileHandle: fileIo.File | null = null;
    try {
      if (!(await fileIo.access(filePath))) {
        return '';
      }
      fileHandle = await fileIo.open(filePath, fileIo.OpenMode.READ_ONLY);
      const st: fileIo.Stat = await fileIo.stat(fileHandle.fd);
      if (st.size <= 0 || st.size > 4096) {
        return '';
      }
      const buf: ArrayBuffer = new ArrayBuffer(st.size);
      const readLen: number = await fileIo.read(fileHandle.fd, buf);
      if (readLen <= 0) {
        return '';
      }
      const decoder: util.TextDecoder = util.TextDecoder.create('utf-8');
      return decoder.decodeToString(new Uint8Array(buf, 0, readLen));
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'readTextFileAsync', CohavoraLogger.formatSafeError(err as Object));
      return '';
    } finally {
      if (fileHandle !== null) {
        try {
          await fileIo.close(fileHandle);
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'readTextFileAsync.close', CohavoraLogger.formatSafeError(err as Object));
        }
      }
    }
  }

  private static async hasReadyMarkerAsync(dirPath: string): Promise<boolean> {
    const marker = await OhosOfflineMeetingSpeech.readTextFileAsync(`${dirPath}/${ASR_READY_MARKER}`);
    return marker === ASR_READY_CONTENT && await OhosOfflineMeetingSpeech.hasRequiredAssetsAsync(dirPath);
  }

  private static async hasRequiredAssetsAsync(dirPath: string): Promise<boolean> {
    try {
      const names = await fileIo.listFile(dirPath);
      // Sherpa accepts CTC or a complete transducer. Other backend layouts are validated by native readiness.
      if (!names.some((name: string): boolean => name.endsWith('.onnx') || name === 'tokens.txt')) {
        return names.some((name: string): boolean => name !== ASR_READY_MARKER && name !== ASR_VERSION_MARKER);
      }
      const required: Array<string> = names.includes('encoder.onnx') && names.includes('decoder.onnx') &&
        names.includes('joiner.onnx') ? ['tokens.txt', 'encoder.onnx', 'decoder.onnx', 'joiner.onnx'] :
        ['tokens.txt', 'model.onnx'];
      for (const name of required) {
        if (!names.includes(name)) return false;
        const stat = await fileIo.stat(`${dirPath}/${name}`);
        if (!stat.isFile() || stat.size <= 0) return false;
      }
      return true;
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'hasRequiredAssetsAsync', CohavoraLogger.formatSafeError(err as Object));
      return false;
    }
  }

  private static async ensureDirectoryAsync(dirPath: string): Promise<void> {
    try {
      if (await fileIo.access(dirPath)) {
        return;
      }
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'ensureDirectory.access', CohavoraLogger.formatSafeError(err as Object));
    }
    await fileIo.mkdir(dirPath, true);
  }

  private static async removeRecursiveAsync(targetPath: string): Promise<void> {
    try {
      if (!(await fileIo.access(targetPath))) {
        return;
      }
      const st: fileIo.Stat = await fileIo.stat(targetPath);
      if (st.isDirectory()) {
        const children: Array<string> = await fileIo.listFile(targetPath);
        for (let i: number = 0; i < children.length; i++) {
          await OhosOfflineMeetingSpeech.removeRecursiveAsync(`${targetPath}/${children[i]}`);
        }
        await fileIo.rmdir(targetPath);
      } else {
        await fileIo.unlink(targetPath);
      }
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'removeRecursiveAsync', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  private static async writeTextFileAsync(filePath: string, text: string): Promise<void> {
    const buf: ArrayBuffer = new ArrayBuffer(text.length);
    const bytes: Uint8Array = new Uint8Array(buf);
    for (let i: number = 0; i < text.length; i++) {
      bytes[i] = text.charCodeAt(i) & 0xff;
    }
    const f: fileIo.File = await fileIo.open(
      filePath,
      fileIo.OpenMode.READ_WRITE | fileIo.OpenMode.CREATE | fileIo.OpenMode.TRUNC
    );
    try {
      if (await fileIo.write(f.fd, buf) !== buf.byteLength) throw new Error('Incomplete ASR marker write');
    } finally {
      await fileIo.close(f);
    }
  }

  private static async writeBytesFileAsync(filePath: string, data: Uint8Array): Promise<void> {
    const copyBuf: ArrayBuffer = new ArrayBuffer(data.byteLength);
    new Uint8Array(copyBuf).set(data);
    const f: fileIo.File = await fileIo.open(
      filePath,
      fileIo.OpenMode.READ_WRITE | fileIo.OpenMode.CREATE | fileIo.OpenMode.TRUNC
    );
    try {
      if (await fileIo.write(f.fd, copyBuf) !== copyBuf.byteLength) throw new Error('Incomplete ASR asset write');
    } finally {
      await fileIo.close(f);
    }
  }

  private static async copyRawDirRecursive(
    context: common.Context,
    rawRelPath: string,
    destDir: string,
    skipMetadataFiles: boolean = false
  ): Promise<boolean> {
    let entries: Array<string> = [];
    try {
      entries = await context.resourceManager.getRawFileList(rawRelPath);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'copyRawDir.list', err as Object);
      return false;
    }
    if (entries.length === 0) {
      return false;
    }
    let copiedAny: boolean = false;
    for (let i: number = 0; i < entries.length; i++) {
      const name: string = entries[i];
      if (name.length === 0 || name === '.' || name === '..') {
        continue;
      }
      if (skipMetadataFiles && (name === 'id' || name === 'language')) {
        continue;
      }
      const nextRaw: string = `${rawRelPath}/${name}`;
      const nextDest: string = `${destDir}/${name}`;
      let isSubdir: boolean = false;
      try {
        const subList: Array<string> = await context.resourceManager.getRawFileList(nextRaw);
        if (subList.length > 0) {
          isSubdir = true;
        }
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'copyRawDir.probeSubdir', CohavoraLogger.formatSafeError(err as Object));
        isSubdir = false;
      }
      if (isSubdir) {
        await OhosOfflineMeetingSpeech.ensureDirectoryAsync(nextDest);
        const subOk: boolean = await OhosOfflineMeetingSpeech.copyRawDirRecursive(
          context,
          nextRaw,
          nextDest,
          false
        );
        if (!subOk) return false;
        copiedAny = true;
      } else {
        try {
          const bytes: Uint8Array = await context.resourceManager.getRawFileContent(nextRaw);
          await OhosOfflineMeetingSpeech.writeBytesFileAsync(nextDest, bytes);
          copiedAny = true;
        } catch (err) {
          CohavoraLogger.warn(LOG_TAG, 'copyRawDir.writeFile', err as Object);
          return false;
        }
      }
    }
    return copiedAny;
  }
}
