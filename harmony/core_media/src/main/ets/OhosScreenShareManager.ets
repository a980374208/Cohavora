// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { display, LengthMetricsUnit } from '@kit.ArkUI';
import { deviceInfo } from '@kit.BasicServicesKit';
import { image } from '@kit.ImageKit';
import {
  CohavoraLogger,
  KernelNativeBridge,
  KernelTrackSource,
  KernelVideoFormat,
  NativeCpuVideoPlane,
  NativePublishAudioOptions,
  NativePublishVideoOptions
} from 'core_kernel';
import { AppStrings } from 'core_model';
import { MeetingRetirement, MeetingTaskSlot } from './MeetingSessionTasks';

const LOG_TAG: string = 'OhosScreenShare';

export enum ScreenShareFailureReason {
  NONE = 'none',
  EMULATOR_UNSUPPORTED = 'emulator_unsupported',
  CANCELED = 'canceled',
  TIMEOUT = 'timeout',
  NATIVE_ERROR = 'native_error',
  PUBLISH_FAILED = 'publish_failed'
}

export interface ScreenShareOptions {
  captureSystemAudio: boolean;
  privacyModeEnabled: boolean;
  highClarityMode: boolean;
  frameWidth: number;
  frameHeight: number;
  videoCodec?: string;
}

export function resolveSharePresetOptions(
  highClarityMode: boolean,
  captureSystemAudio: boolean,
  privacyModeEnabled: boolean,
  videoCodec?: string
): ScreenShareOptions {
  const longSide: number = highClarityMode ? 1920 : 1280;
  const shortSide: number = highClarityMode ? 1080 : 720;
  let landscape: boolean = false;
  try {
    const disp = display.getDefaultDisplaySync();
    landscape = disp.width > disp.height;
  } catch (err) {
    CohavoraLogger.debug(LOG_TAG, 'resolveSharePreset.display', CohavoraLogger.formatSafeError(err as Object));
  }
  return {
    captureSystemAudio: captureSystemAudio,
    privacyModeEnabled: privacyModeEnabled,
    highClarityMode: highClarityMode,
    frameWidth: landscape ? longSide : shortSide,
    frameHeight: landscape ? shortSide : longSide,
    videoCodec: videoCodec
  };
}

export function createDefaultScreenShareOptions(): ScreenShareOptions {
  return resolveSharePresetOptions(false, false, true);
}

/**
 * Coordinates C++ native NDK OH_AVScreenCapture zero-copy surface & system-audio
 * capture with KernelNativeBridge screen-share track publishing.
 */
export class OhosScreenShareManager {
  private generation: number = 0;
  private readonly pending = new MeetingTaskSlot();
  private rotationChangeListener: ((displayId: number) => void) | null = null;
  private lastDisplayLandscape: boolean = false;
  private nativeCaptureHandle: number = 0;
  private videoSourceHandle: number = 0;
  private audioSourceHandle: number = 0;
  private publishedTrackSid: string = '';
  private publishedAudioTrackSid: string = '';
  private boundRoomHandle: number = 0;
  private sharing: boolean = false;
  private starting: boolean = false;
  private paused: boolean = false;
  private pendingRotationRestart: boolean = false;
  private pendingAudioRestart: boolean = false;
  private capturedContentVisible: boolean = true;
  private excludeWindowIds: Array<number> = [];
  private lastFailureReason: ScreenShareFailureReason = ScreenShareFailureReason.NONE;
  private options: ScreenShareOptions = createDefaultScreenShareOptions();
  private preferredVideoCodec: string = 'auto';
  private frameMetadataFlags: number = 0;

  private readonly onStopped: (room: number) => void;
  public onStateChanged?: () => void;

  constructor(onStopped: (room: number) => void, onStateChanged?: () => void) {
    this.onStopped = onStopped;
    this.onStateChanged = onStateChanged;
  }

  public static isEmulatorDevice(): boolean {
    const model: string = (deviceInfo.productModel || '').toLowerCase();
    const hw: string = (deviceInfo.hardwareModel || '').toLowerCase();
    return model.includes('emulator') || hw.includes('emulator');
  }

  public isSharing(): boolean {
    return this.sharing;
  }

  public setFrameMetadataFlags(flags: number): void {
    this.frameMetadataFlags = flags > 0 ? (flags & 0xFF) : 0;
  }

  public isStarting(): boolean {
    return this.starting;
  }

  public isPaused(): boolean {
    return this.paused;
  }

  public isCapturedContentVisible(): boolean {
    return this.capturedContentVisible;
  }

  public setExcludeWindowIds(ids: Array<number>): void {
    const cleaned: Array<number> = [];
    for (let i: number = 0; i < ids.length; i++) {
      const wid: number = Math.trunc(ids[i]);
      if (Number.isFinite(wid) && wid > 0) {
        cleaned.push(wid);
      }
    }
    this.excludeWindowIds = cleaned;
  }

  public getLastFailureReason(): ScreenShareFailureReason {
    return this.lastFailureReason;
  }

  public getOptions(): ScreenShareOptions {
    return this.options;
  }

  public getPublishedTrackSid(): string {
    return this.publishedTrackSid;
  }

  private armStartupStage(generation: number, delayMs: number): void {
    this.pending.arm(generation, delayMs, () => {
      if (generation === this.generation && this.lastFailureReason === ScreenShareFailureReason.NONE) {
        this.lastFailureReason = ScreenShareFailureReason.TIMEOUT;
      }
    });
  }

  private readIsLandscape(): boolean {
    try {
      const disp = display.getDefaultDisplaySync();
      return disp.width > disp.height;
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'readIsLandscape', CohavoraLogger.formatSafeError(err as Object));
      return this.options.frameWidth > this.options.frameHeight;
    }
  }

  private registerDisplayRotationObserver(): void {
    this.unregisterDisplayRotationObserver();
    this.lastDisplayLandscape = this.readIsLandscape();
    const expectedGen: number = this.generation;
    const listener = (_displayId: number): void => {
      if (!this.sharing || expectedGen !== this.generation) {
        return;
      }
      const nowLandscape: boolean = this.readIsLandscape();
      if (nowLandscape === this.lastDisplayLandscape) {
        return;
      }
      this.lastDisplayLandscape = nowLandscape;
      const targetRoom: number = this.boundRoomHandle;
      if (targetRoom <= 0) {
        return;
      }
      const nextOpts: ScreenShareOptions = resolveSharePresetOptions(
        this.options.highClarityMode,
        this.options.captureSystemAudio,
        this.options.privacyModeEnabled,
        this.preferredVideoCodec
      );
      const fps: number = nextOpts.highClarityMode ? 12 : 24;
      let hotUpdated: boolean = false;
      if (this.nativeCaptureHandle > 0) {
        try {
          hotUpdated = KernelNativeBridge.screenCaptureUpdateVideoSpec(
            this.nativeCaptureHandle,
            nextOpts.frameWidth,
            nextOpts.frameHeight,
            fps
          );
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'rotationHotUpdate', CohavoraLogger.formatSafeError(err as Object));
          hotUpdated = false;
        }
      }
      if (hotUpdated) {
        this.options = nextOpts;
        this.pendingRotationRestart = false;
        return;
      }
      if (this.paused) {
        this.options = nextOpts;
        this.pendingRotationRestart = true;
        return;
      }
      // startScreenShare retires this generation and its listener synchronously.
      this.startScreenShare(targetRoom, nextOpts).catch((err: Object): void => {
        CohavoraLogger.warn(LOG_TAG, 'rotationRestart.startScreenShare', err);
      });
    };
    this.rotationChangeListener = listener;
    try {
      display.on('change', listener);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'registerRotationObserver', CohavoraLogger.formatSafeError(err as Object));
      this.rotationChangeListener = null;
    }
  }

  private unregisterDisplayRotationObserver(): void {
    const listener = this.rotationChangeListener;
    this.rotationChangeListener = null;
    if (listener !== null) {
      try {
        display.off('change', listener);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'unregisterRotationObserver', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  public async startScreenShare(
    roomHandle: number,
    options: ScreenShareOptions = createDefaultScreenShareOptions()
  ): Promise<string> {
    if (this.starting) {
      return '';
    }
    const generation = this.generation + 1;
    this.stopScreenShare();
    if (generation !== this.generation) return '';
    this.lastFailureReason = ScreenShareFailureReason.NONE;
    if (OhosScreenShareManager.isEmulatorDevice()) {
      this.lastFailureReason = ScreenShareFailureReason.EMULATOR_UNSUPPORTED;
      return '';
    }
    this.starting = true;
    this.capturedContentVisible = true;
    this.boundRoomHandle = roomHandle;
    this.options = options;
    if (options.videoCodec !== undefined && options.videoCodec.trim().length > 0) {
      this.preferredVideoCodec = options.videoCodec.trim().toLowerCase();
    } else {
      this.preferredVideoCodec = 'auto';
    }
    const fps: number = options.highClarityMode ? 12 : 24;
    try {
      this.videoSourceHandle = KernelNativeBridge.videoSourceCreate({
        width: options.frameWidth, height: options.frameHeight, fps: fps,
        format: KernelVideoFormat.OHOS_NATIVE_BUFFER
      });
      if (options.captureSystemAudio) {
        this.audioSourceHandle = KernelNativeBridge.audioSourceCreate({
          sampleRate: 48000, channels: 2, frameDurationMs: 20
        });
      }
      const consent = this.pending.begin(generation);
      this.armStartupStage(generation, 20000);
      const capture = KernelNativeBridge.screenCaptureCreate({
        width: options.frameWidth, height: options.frameHeight, fps: fps,
        captureSystemAudio: options.captureSystemAudio, audioSampleRate: 48000, audioChannels: 2, displayId: 0,
        excludeWindowIds: this.excludeWindowIds.slice()
      }, this.videoSourceHandle, this.audioSourceHandle, '', (state: number, error: number): void => {
        if (generation !== this.generation) return;
        if (error === 0 && state === 0) {
          consent.finish(true);
        } else if (state === 1000) {
          this.capturedContentVisible = false;
          this.onStateChanged?.();
        } else if (state === 1001) {
          this.capturedContentVisible = true;
          this.onStateChanged?.();
        } else if (state === 11) {
          const alreadyPaused: boolean = this.paused;
          this.paused = true;
          if (this.boundRoomHandle > 0 && this.publishedAudioTrackSid.length > 0) {
            try {
              KernelNativeBridge.roomSetTrackMuted(this.boundRoomHandle, this.publishedAudioTrackSid, true);
            } catch (err) {
              CohavoraLogger.debug(LOG_TAG, 'onPaused.muteAudio', CohavoraLogger.formatSafeError(err as Object));
            }
          }
          if (!alreadyPaused) {
            this.pushPausedPrivacyFrame(generation).catch((err: Object): void => {
              CohavoraLogger.warn(LOG_TAG, 'onPaused.pushPrivacyFrame', err);
            });
          }
          this.onStateChanged?.();
        } else if (state === 12) {
          if (this.restartOnResume()) return;
          this.paused = false;
          if (this.boundRoomHandle > 0 && this.publishedAudioTrackSid.length > 0) {
            try {
              KernelNativeBridge.roomSetTrackMuted(
                this.boundRoomHandle,
                this.publishedAudioTrackSid,
                !this.options.captureSystemAudio
              );
            } catch (err) {
              CohavoraLogger.debug(LOG_TAG, 'onResumed.unmuteAudio', CohavoraLogger.formatSafeError(err as Object));
            }
          }
          this.onStateChanged?.();
        } else if (error !== 0 || state < 0 || (state >= 1 && state <= 4) || state === 10 || state === 1002) {
          const wasSharing: boolean = this.sharing;
          if (!wasSharing && this.lastFailureReason === ScreenShareFailureReason.NONE) {
            this.lastFailureReason = state === 1
              ? ScreenShareFailureReason.CANCELED
              : ScreenShareFailureReason.NATIVE_ERROR;
          }
          this.stopScreenShare();
          if (wasSharing && generation + 1 === this.generation) {
            this.onStopped(roomHandle);
          }
        }
      });
      if (generation !== this.generation) {
        if (capture > 0) KernelNativeBridge.screenCaptureDestroy(capture);
        return '';
      }
      this.nativeCaptureHandle = capture;
      if (!capture || !KernelNativeBridge.screenCaptureStart(capture)) {
        if (generation === this.generation && this.lastFailureReason === ScreenShareFailureReason.NONE) {
          this.lastFailureReason = ScreenShareFailureReason.NATIVE_ERROR;
        }
        return '';
      }
      const granted = await consent.result;
      if (generation !== this.generation || !granted) return '';
      const videoOptions: NativePublishVideoOptions = {
        name: 'screen', source: KernelTrackSource.SCREEN_SHARE, width: options.frameWidth,
        // Clarity can change in place. The capture preset controls cadence;
        // do not pin the sender and reconnect plan to the starting mode.
        height: options.frameHeight, fps: 0, maxBitrateBps: 0,
        simulcast: false, videoCodec: this.preferredVideoCodec, frameMetadataFlags: this.frameMetadataFlags
      };
      const publication = this.pending.begin(generation);
      this.armStartupStage(generation, 5000);
      // Install the cancellation token before the native call. Its callback may
      // run synchronously, in which case the confirmed SID must win.
      this.publishedTrackSid = `pending_video:${this.videoSourceHandle}`;
      KernelNativeBridge.roomPublishVideoTrack(
        roomHandle, this.videoSourceHandle, videoOptions, (ok: boolean, sid: string): void => {
          const confirmed: boolean = ok && sid.length > 0;
          if (generation !== this.generation || !publication.finish(confirmed)) return;
          if (confirmed) this.publishedTrackSid = sid;
          else this.lastFailureReason = ScreenShareFailureReason.PUBLISH_FAILED;
        }
      );
      if (!await publication.result || generation !== this.generation) return '';
      if (this.audioSourceHandle > 0) {
        if (this.options.captureSystemAudio) {
          await this.publishSystemAudio(roomHandle, generation);
        } else {
          this.retireSystemAudio(roomHandle);
        }
        if (generation !== this.generation) return '';
      }
      this.sharing = true;
      this.registerDisplayRotationObserver();
      this.onStateChanged?.();
      return generation === this.generation ? this.publishedTrackSid : '';
    } finally {
      if (generation === this.generation) {
        this.starting = false;
        if (!this.sharing) this.stopScreenShare();
      }
    }
  }

  private async publishSystemAudio(room: number, generation: number): Promise<void> {
    const source = this.audioSourceHandle;
    const options: NativePublishAudioOptions = {
      name: 'screen_audio', source: KernelTrackSource.SCREEN_SHARE_AUDIO, dtx: false, red: true
    };
    const publication = this.pending.begin(generation);
    // System audio is optional. On timeout keep the confirmed video and retire
    // only this source. The bridge unpublishes a late SID for a pending token.
    this.pending.arm(generation, 5000, () => {});
    this.publishedAudioTrackSid = `pending_audio:${source}`;
    try {
      KernelNativeBridge.roomPublishAudioTrack(room, source, options, (ok: boolean, sid: string): void => {
        const confirmed: boolean = ok && sid.length > 0;
        if (generation !== this.generation || !publication.finish(confirmed)) return;
        if (confirmed) this.publishedAudioTrackSid = sid;
      });
    } catch (err) {
      publication.finish(false);
      CohavoraLogger.warn(LOG_TAG, 'startScreenShare.publishAudio', err as Object);
    }
    const published = await publication.result;
    if (generation !== this.generation || source !== this.audioSourceHandle) return;
    if (published && this.options.captureSystemAudio) return;
    this.retireSystemAudio(room);
  }

  private retireSystemAudio(room: number): void {
    const source = this.audioSourceHandle;
    const sid = this.publishedAudioTrackSid;
    this.publishedAudioTrackSid = '';
    this.audioSourceHandle = 0;
    const cleanup = new MeetingRetirement();
    cleanup.releaseTrack('audio', room, source, sid,
      KernelNativeBridge.roomUnpublishTrack, KernelNativeBridge.audioSourceDestroy);
    if (cleanup.failed.length > 0) CohavoraLogger.warn(LOG_TAG, 'retireSystemAudio', cleanup.failed.join(','));
  }

  private delayMs(ms: number): Promise<void> {
    return new Promise<void>((resolve) => {
      setTimeout(() => {
        resolve();
      }, ms);
    });
  }

  private createSolidDarkRgbaBuffer(width: number, height: number): ArrayBuffer {
    const rowBytes: number = width * 4;
    const buffer: ArrayBuffer = new ArrayBuffer(rowBytes * height);
    const bytes: Uint8Array = new Uint8Array(buffer);
    const row: Uint8Array = new Uint8Array(rowBytes);
    for (let x: number = 0; x < rowBytes; x += 4) {
      row[x] = 0x13;
      row[x + 1] = 0x17;
      row[x + 2] = 0x20;
      row[x + 3] = 0xFF;
    }
    for (let y: number = 0; y < height; y++) {
      bytes.set(row, y * rowBytes);
    }
    return buffer;
  }

  private async pushPausedPrivacyFrame(expectedGen: number = this.generation): Promise<void> {
    let rawW: number = this.options.frameWidth > 0 ? this.options.frameWidth : 1280;
    let rawH: number = this.options.frameHeight > 0 ? this.options.frameHeight : 720;
    const maxW: number = rawW >= rawH ? 1280 : 720;
    const maxH: number = rawW >= rawH ? 720 : 1280;
    if (rawW > maxW || rawH > maxH) {
      const scale: number = Math.min(maxW / rawW, maxH / rawH);
      rawW = Math.round(rawW * scale);
      rawH = Math.round(rawH * scale);
    }
    let frameW: number = Math.max(16, Math.floor(rawW / 2) * 2);
    let frameH: number = Math.max(16, Math.floor(rawH / 2) * 2);

    let pm: image.PixelMap | null = null;
    let buffer: ArrayBuffer | null = null;
    let strideBytes: number = frameW * 4;
    try {
      const settings: RenderingContextSettings = new RenderingContextSettings(true);
      const ctx: OffscreenCanvasRenderingContext2D = new OffscreenCanvasRenderingContext2D(
        frameW,
        frameH,
        settings,
        LengthMetricsUnit.PX
      );
      ctx.fillStyle = '#131720';
      ctx.fillRect(0, 0, frameW, frameH);

      const cx: number = Math.round(frameW / 2);
      const cy: number = Math.round(frameH / 2);
      const minSide: number = Math.min(frameW, frameH);
      const badgeSize: number = Math.max(56, Math.round(minSide * 0.12));
      const badgeRadius: number = Math.round(badgeSize * 0.28);
      const badgeX: number = Math.round(cx - badgeSize / 2);
      const badgeY: number = Math.round(cy - badgeSize - Math.round(minSide * 0.04));

      ctx.beginPath();
      ctx.roundRect(badgeX, badgeY, badgeSize, badgeSize, badgeRadius);
      ctx.fillStyle = '#1F2937';
      ctx.fill();
      ctx.lineWidth = Math.max(2, Math.round(badgeSize * 0.03));
      ctx.strokeStyle = '#374151';
      ctx.stroke();

      const barW: number = Math.max(6, Math.round(badgeSize * 0.14));
      const barH: number = Math.max(18, Math.round(badgeSize * 0.42));
      const barGap: number = Math.max(6, Math.round(badgeSize * 0.16));
      const barY: number = Math.round(badgeY + (badgeSize - barH) / 2);
      ctx.fillStyle = '#F8FAFC';
      ctx.fillRect(Math.round(cx - barGap / 2 - barW), barY, barW, barH);
      ctx.fillRect(Math.round(cx + barGap / 2), barY, barW, barH);

      const titlePx: number = Math.max(24, Math.round(minSide * 0.045));
      const subPx: number = Math.max(16, Math.round(minSide * 0.028));
      const titleText: string = AppStrings.get('share_paused_frame_title');
      const subText: string = AppStrings.get('share_paused_frame_subtitle');
      const maxTextWidth: number = Math.round(frameW * 0.84);
      const titleY: number = Math.round(cy + Math.round(minSide * 0.03));
      const subY: number = Math.round(titleY + titlePx * 1.35);

      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillStyle = '#FFFFFF';
      ctx.font = `normal bold ${titlePx}px sans-serif`;
      ctx.fillText(titleText, cx, titleY, maxTextWidth);

      ctx.fillStyle = '#9CA3AF';
      ctx.font = `normal normal ${subPx}px sans-serif`;
      ctx.fillText(subText, cx, subY, maxTextWidth);

      pm = ctx.getPixelMap(0, 0, frameW, frameH);
      let info: image.ImageInfo = pm.getImageInfoSync();
      if (info.pixelFormat !== image.PixelMapFormat.RGBA_8888) {
        try {
          await pm.convertPixelFormat(image.PixelMapFormat.RGBA_8888);
          info = pm.getImageInfoSync();
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'privacyFrame.convertPixelFormat', CohavoraLogger.formatSafeError(err as Object));
        }
      }
      const pmW: number = info.size.width > 0 ? Math.floor(info.size.width / 2) * 2 : frameW;
      const pmH: number = info.size.height > 0 ? Math.floor(info.size.height / 2) * 2 : frameH;
      if (pmW >= 16 && pmH >= 16) {
        frameW = pmW;
        frameH = pmH;
      }
      const byteCount: number = pm.getPixelBytesNumber();
      strideBytes = info.stride >= frameW * 4 ? info.stride : frameW * 4;
      const allocBytes: number = Math.max(byteCount, strideBytes * frameH);
      buffer = new ArrayBuffer(allocBytes);
      pm.readPixelsToBufferSync(buffer);

      if (info.pixelFormat === image.PixelMapFormat.BGRA_8888) {
        const bytes: Uint8Array = new Uint8Array(buffer);
        for (let idx: number = 0; idx + 3 < bytes.length; idx += 4) {
          const bVal: number = bytes[idx];
          bytes[idx] = bytes[idx + 2];
          bytes[idx + 2] = bVal;
        }
      }
      if (strideBytes > frameW * 4) {
        const rowBytes: number = frameW * 4;
        const packed: ArrayBuffer = new ArrayBuffer(rowBytes * frameH);
        const srcBytes: Uint8Array = new Uint8Array(buffer);
        const dstBytes: Uint8Array = new Uint8Array(packed);
        for (let row: number = 0; row < frameH; row++) {
          const srcStart: number = row * strideBytes;
          dstBytes.set(srcBytes.subarray(srcStart, srcStart + rowBytes), row * rowBytes);
        }
        buffer = packed;
        strideBytes = rowBytes;
      }
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'privacyFrame.renderFallback', CohavoraLogger.formatSafeError(err as Object));
      strideBytes = frameW * 4;
      buffer = this.createSolidDarkRgbaBuffer(frameW, frameH);
    } finally {
      if (pm !== null) {
        try {
          await pm.release();
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'privacyFrame.releasePm', CohavoraLogger.formatSafeError(err as Object));
        }
        pm = null;
      }
    }

    try {
      if (buffer === null) {
        return;
      }
      if (expectedGen !== this.generation || !this.sharing || !this.paused || this.videoSourceHandle <= 0) {
        return;
      }
      const plane: NativeCpuVideoPlane = {
        data: buffer,
        strideBytes: strideBytes,
        widthSamples: frameW,
        heightSamples: frameH
      };
      const ts1: number = Date.now() * 1000;
      KernelNativeBridge.videoSourcePushFrame(
        this.videoSourceHandle,
        KernelVideoFormat.RGBA,
        frameW,
        frameH,
        [plane],
        0,
        ts1
      );
      await this.delayMs(60);
      if (expectedGen !== this.generation || !this.sharing || !this.paused || this.videoSourceHandle <= 0) {
        return;
      }
      const ts2: number = Math.max(ts1 + 60000, Date.now() * 1000);
      KernelNativeBridge.videoSourcePushFrame(
        this.videoSourceHandle,
        KernelVideoFormat.RGBA,
        frameW,
        frameH,
        [plane],
        0,
        ts2
      );
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'privacyFrame.pushFrame', err as Object);
    } finally {
      buffer = null;
    }
  }

  private restartOnResume(): boolean {
    // A new capture starts unpaused. Keep the old capture paused until resume
    // instead of publishing even a single frame or audio packet in the interim.
    if (!this.sharing || !this.paused || (!this.pendingRotationRestart && !this.pendingAudioRestart)) return false;
    this.startScreenShare(this.boundRoomHandle, this.options).catch((err: Object): void => {
      CohavoraLogger.warn(LOG_TAG, 'resume.restart', err);
    });
    return true;
  }

  public setPaused(roomHandle: number, paused: boolean): void {
    if (!this.sharing || (roomHandle > 0 && roomHandle !== this.boundRoomHandle)) {
      return;
    }
    if (!paused && this.restartOnResume()) return;
    this.paused = paused;
    const targetRoom: number = roomHandle > 0 ? roomHandle : this.boundRoomHandle;
    if (paused) {
      if (this.nativeCaptureHandle > 0) {
        try {
          KernelNativeBridge.screenCaptureSetPaused(this.nativeCaptureHandle, true);
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'setPaused.pauseCapture', CohavoraLogger.formatSafeError(err as Object));
        }
      }
      if (targetRoom > 0 && this.publishedAudioTrackSid.length > 0) {
        try {
          KernelNativeBridge.roomSetTrackMuted(targetRoom, this.publishedAudioTrackSid, true);
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'setPaused.muteAudio', CohavoraLogger.formatSafeError(err as Object));
        }
      }
      this.pushPausedPrivacyFrame(this.generation).catch((err: Object): void => {
        CohavoraLogger.warn(LOG_TAG, 'setPaused.pushPrivacyFrame', err);
      });
    } else {
      if (targetRoom > 0 && this.publishedAudioTrackSid.length > 0) {
        try {
          KernelNativeBridge.roomSetTrackMuted(
            targetRoom,
            this.publishedAudioTrackSid,
            !this.options.captureSystemAudio
          );
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'setPaused.unmuteAudio', CohavoraLogger.formatSafeError(err as Object));
        }
      }
      if (this.nativeCaptureHandle > 0) {
        try {
          KernelNativeBridge.screenCaptureSetPaused(this.nativeCaptureHandle, false);
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'setPaused.resumeCapture', CohavoraLogger.formatSafeError(err as Object));
        }
      }
    }
    this.onStateChanged?.();
  }

  public setHighClarityMode(highClarity: boolean): boolean {
    const nextOpts: ScreenShareOptions = resolveSharePresetOptions(
      highClarity,
      this.options.captureSystemAudio,
      this.options.privacyModeEnabled,
      this.preferredVideoCodec
    );
    this.options = nextOpts;
    if (!this.sharing || this.nativeCaptureHandle <= 0) {
      return false;
    }
    const fps: number = highClarity ? 12 : 24;
    let updated: boolean = false;
    try {
      updated = KernelNativeBridge.screenCaptureUpdateVideoSpec(
        this.nativeCaptureHandle,
        nextOpts.frameWidth,
        nextOpts.frameHeight,
        fps
      );
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'setHighClarityMode', err as Object);
      updated = false;
    }
    if (updated) this.pendingRotationRestart = false;
    this.onStateChanged?.();
    return updated;
  }

  public presentPicker(): boolean {
    if (!this.sharing || this.nativeCaptureHandle <= 0) {
      return false;
    }
    try {
      return KernelNativeBridge.screenCapturePresentPicker(this.nativeCaptureHandle);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'presentPicker', err as Object);
      return false;
    }
  }

  public setSystemAudioEnabled(enabled: boolean): void {
    const targetRoom: number = this.boundRoomHandle;
    this.options = {
      captureSystemAudio: enabled,
      privacyModeEnabled: this.options.privacyModeEnabled,
      highClarityMode: this.options.highClarityMode,
      frameWidth: this.options.frameWidth,
      frameHeight: this.options.frameHeight,
      videoCodec: this.preferredVideoCodec
    };
    this.pendingAudioRestart = this.paused && enabled && this.sharing && this.audioSourceHandle <= 0;
    if (this.pendingAudioRestart) return;
    if (!enabled && this.starting && !this.sharing && this.publishedAudioTrackSid.length > 0) {
      // Consent and video publication use the same slot. Only an audio SID or
      // pending_audio token identifies the stage we may cancel here.
      this.pending.cancel();
      this.retireSystemAudio(targetRoom);
      return;
    }
    if (enabled && this.sharing && targetRoom > 0 && this.audioSourceHandle <= 0) {
      this.startScreenShare(targetRoom, this.options).catch((err: Object): void => {
        CohavoraLogger.warn(LOG_TAG, 'setSystemAudioEnabled.restart', err);
      });
      return;
    }
    if (this.sharing && this.boundRoomHandle > 0 && this.publishedAudioTrackSid.length > 0) {
      try {
        KernelNativeBridge.roomSetTrackMuted(
          this.boundRoomHandle,
          this.publishedAudioTrackSid,
          !enabled || this.paused
        );
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'setSystemAudioEnabled.mute', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  public stopScreenShare(roomHandle: number = 0): void {
    if (roomHandle > 0 && this.boundRoomHandle > 0 && roomHandle !== this.boundRoomHandle) return;
    const retiring = ++this.generation;
    const wasSharing = this.sharing;
    const target = this.boundRoomHandle > 0 ? this.boundRoomHandle : roomHandle;
    const capture = this.nativeCaptureHandle;
    const video = this.videoSourceHandle;
    const audio = this.audioSourceHandle;
    const videoSid = this.publishedTrackSid;
    const audioSid = this.publishedAudioTrackSid;
    this.starting = false;
    this.sharing = false;
    this.paused = false;
    this.pendingRotationRestart = false;
    this.pendingAudioRestart = false;
    this.capturedContentVisible = true;
    this.nativeCaptureHandle = 0;
    this.videoSourceHandle = 0;
    this.audioSourceHandle = 0;
    this.publishedTrackSid = '';
    this.publishedAudioTrackSid = '';
    this.boundRoomHandle = 0;
    const cleanup = new MeetingRetirement();
    cleanup.release('pending', () => this.pending.cancel());
    cleanup.release('rotation', () => this.unregisterDisplayRotationObserver());
    if (capture > 0) {
      cleanup.release('stop', () => KernelNativeBridge.screenCaptureStop(capture));
      cleanup.release('capture', () => KernelNativeBridge.screenCaptureDestroy(capture));
    }
    cleanup.releaseTrack('video', target, video, videoSid,
      KernelNativeBridge.roomUnpublishTrack, KernelNativeBridge.videoSourceDestroy);
    cleanup.releaseTrack('audio', target, audio, audioSid,
      KernelNativeBridge.roomUnpublishTrack, KernelNativeBridge.audioSourceDestroy);
    if (cleanup.failed.length > 0) CohavoraLogger.warn(LOG_TAG, 'stopScreenShare', cleanup.failed.join(','));
    if (wasSharing && retiring === this.generation) this.onStateChanged?.();
  }
}
