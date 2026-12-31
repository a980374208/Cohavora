// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { fileIo } from '@kit.CoreFileKit';
import {
  BusinessNativeBridge,
  CohavoraLogger,
  KernelNativeBridge,
  NativeRecorderConfig,
  NativeRecorderStats
} from 'core_kernel';
import { RecordingPhase, RecordingStatus } from 'core_model';

const LOG_TAG: string = 'LocalMeetingRecorder';

interface RecordingFileEntry {
  path: string;
  mtime: number;
}

export class LocalMeetingRecorder {
  private handle: number = 0;
  private attachedRoomHandle: number = 0;
  private outputDir: string;
  private paused: boolean = false;
  private stateListener: ((state: number, detail: string) => void) | null = null;

  constructor(outputDir: string) {
    this.outputDir = outputDir;
  }

  public isRecording(): boolean {
    return this.handle > 0;
  }

  public isPaused(): boolean {
    return this.paused;
  }

  public getHandle(): number {
    return this.handle;
  }

  public rebindRoom(roomHandle: number): void {
    if (this.handle <= 0 || roomHandle <= 0) {
      return;
    }
    try {
      KernelNativeBridge.roomAttachRecorder(roomHandle, this.handle);
      this.attachedRoomHandle = roomHandle;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'rebindRoom', err as Object);
    }
  }

  public setStateCallback(listener: ((state: number, detail: string) => void) | null): void {
    this.stateListener = listener;
    if (this.handle > 0) {
      this.bindStateCallback(this.handle);
    }
  }

  private bindStateCallback(handle: number): void {
    const listener = this.stateListener;
    if (listener === null) {
      BusinessNativeBridge.recorderSetStateCallback(handle, null);
      return;
    }
    BusinessNativeBridge.recorderSetStateCallback(handle, (state: number, detail: string): void => {
      if (this.handle === handle && this.stateListener === listener) listener(state, detail);
    });
  }

  public start(roomHandle: number, filePrefix: string, recordAudio: boolean = true, recordVideo: boolean = false): void {
    this.stop();
    this.pruneOldRecordingsAsync(9).catch((err: Object): void => {
      CohavoraLogger.debug(LOG_TAG, 'start.pruneOld', CohavoraLogger.formatSafeError(err));
    });
    const config: NativeRecorderConfig = {
      outputDir: this.outputDir,
      filePrefix: filePrefix,
      recordAudio: recordAudio,
      recordVideo: recordVideo,
      maxSegmentMinutes: 60
    };
    const recHandle: number = BusinessNativeBridge.recorderCreate(config);
    this.handle = recHandle;
    let attemptedStart: boolean = false;
    try {
      if (this.stateListener !== null) this.bindStateCallback(recHandle);
      if (roomHandle > 0) {
        KernelNativeBridge.roomAttachRecorder(roomHandle, recHandle);
        this.attachedRoomHandle = roomHandle;
      }
      attemptedStart = true;
      BusinessNativeBridge.recorderStart(recHandle);
    } catch (err) {
      if (this.handle === recHandle) {
        try {
          this.release(false, attemptedStart);
        } catch (cleanupError) {
          CohavoraLogger.warn(LOG_TAG, 'start.rollback', cleanupError as Object);
        }
      }
      throw err as Error;
    }
  }

  public pause(): void {
    if (this.handle <= 0 || this.paused) {
      return;
    }
    BusinessNativeBridge.recorderPause(this.handle);
    this.paused = true;
  }

  public resume(): void {
    if (this.handle <= 0 || !this.paused) {
      return;
    }
    BusinessNativeBridge.recorderResume(this.handle);
    this.paused = false;
  }

  public feedLocalPcm(pcmBuffer: ArrayBuffer, sampleRate: number, channels: number): void {
    if (this.handle <= 0 || this.paused || pcmBuffer.byteLength <= 0) {
      return;
    }
    BusinessNativeBridge.recorderPushAudioPcm16(
      this.handle,
      pcmBuffer,
      sampleRate,
      channels,
      Date.now() * 1000
    );
  }

  public feedRemotePcm(
    speakerKey: string,
    pcmBuffer: ArrayBuffer,
    sampleRate: number,
    channels: number
  ): void {
    if (this.handle <= 0 || this.paused || pcmBuffer.byteLength <= 0) {
      return;
    }
    BusinessNativeBridge.recorderPushRemotePcm16(
      this.handle,
      speakerKey,
      pcmBuffer,
      sampleRate,
      channels
    );
  }

  public flushPendingFrames(maxFrames: number = 0): number {
    if (this.handle <= 0) {
      return 0;
    }
    return BusinessNativeBridge.recorderFlushPendingFrames(this.handle, maxFrames);
  }

  public stop(): void {
    this.release(true, true);
  }

  private release(flush: boolean, stop: boolean): void {
    if (this.handle <= 0) {
      return;
    }
    const h: number = this.handle;
    const room: number = this.attachedRoomHandle;
    this.handle = 0;
    this.attachedRoomHandle = 0;
    this.paused = false;
    if (flush) {
      try {
        BusinessNativeBridge.recorderFlushPendingFrames(h, 0);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stop.flush', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    try {
      BusinessNativeBridge.recorderSetStateCallback(h, null);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'stop.clearCallback', CohavoraLogger.formatSafeError(err as Object));
    }
    if (room > 0) {
      try {
        KernelNativeBridge.roomAttachRecorder(room, 0);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stop.detachRoom', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    try {
      if (stop) BusinessNativeBridge.recorderStop(h);
    } finally {
      BusinessNativeBridge.recorderDestroy(h);
      if (flush) this.pruneOldRecordings(10);
    }
  }

  public pruneOldRecordings(maxKeep: number = 10): void {
    this.pruneOldRecordingsAsync(maxKeep).catch((err: Object): void => {
      CohavoraLogger.debug(LOG_TAG, 'pruneOldRecordings', CohavoraLogger.formatSafeError(err));
    });
  }

  public async pruneOldRecordingsAsync(maxKeep: number = 10): Promise<void> {
    if (this.outputDir.length === 0 || maxKeep <= 0) {
      return;
    }
    try {
      const names: Array<string> = await fileIo.listFile(this.outputDir);
      const wavs: Array<RecordingFileEntry> = [];
      for (let i: number = 0; i < names.length; i++) {
        const name: string = names[i];
        if (!name.toLowerCase().endsWith('.wav')) {
          continue;
        }
        const fullPath: string = `${this.outputDir}/${name}`;
        try {
          const st: fileIo.Stat = await fileIo.stat(fullPath);
          wavs.push({ path: fullPath, mtime: st.mtime });
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'pruneOld.stat', CohavoraLogger.formatSafeError(err as Object));
        }
      }
      if (wavs.length <= maxKeep) {
        return;
      }
      wavs.sort((a: RecordingFileEntry, b: RecordingFileEntry) => b.mtime - a.mtime);
      for (let i: number = maxKeep; i < wavs.length; i++) {
        try {
          await fileIo.unlink(wavs[i].path);
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'pruneOld.unlink', CohavoraLogger.formatSafeError(err as Object));
        }
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'pruneOldRecordingsAsync', err as Object);
    }
  }

  public getStatus(): RecordingStatus {
    if (this.handle <= 0) {
      return {
        phase: RecordingPhase.IDLE,
        durationMs: 0,
        bytesWritten: 0,
        outputPath: '',
        errorMessage: ''
      };
    }
    const stats: NativeRecorderStats = BusinessNativeBridge.recorderGetStats(this.handle);
    return {
      phase: stats.lastError.length > 0
        ? RecordingPhase.ERROR
        : (this.paused ? RecordingPhase.PAUSED : (stats.active ? RecordingPhase.RECORDING : RecordingPhase.IDLE)),
      durationMs: stats.durationMs,
      bytesWritten: stats.bytesWritten,
      outputPath: stats.lastSegmentPath,
      errorMessage: stats.lastError
    };
  }
}
