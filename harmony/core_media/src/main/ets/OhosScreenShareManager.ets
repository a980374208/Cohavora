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
  private finishPending: ((started: boolean) => void) | null = null;
  private startWatchdogTimerId: number = -1;
  private rotationChangeListener: ((displayId: number) => void) | null = null;
  private lastDisplayLandscape: boolean = false;
  private rotationRestartInFlight: boolean = false;
  private nativeCaptureHandle: number = 0;
  private videoSourceHandle: number = 0;
  private audioSourceHandle: number = 0;
  private publishedTrackSid: string = '';
  private publishedAudioTrackSid: string = '';
  private boundRoomHandle: number = 0;
  private sharing: boolean = false;
  private starting: boolean = false;
  private paused: boolean = false;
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

  private clearWatchdog(): void {
    if (this.startWatchdogTimerId >= 0) {
      clearTimeout(this.startWatchdogTimerId);
      this.startWatchdogTimerId = -1;
    }
  }

  private armWatchdog(timeoutMs: number, expectedGen: number, onExpire: () => void): void {
    this.clearWatchdog();
    this.startWatchdogTimerId = setTimeout(() => {
      this.startWatchdogTimerId = -1;
      if (expectedGen === this.generation) {
        onExpire();
      }
    }, timeoutMs);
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
      if (!this.sharing || expectedGen !== this.generation || this.rotationRestartInFlight) {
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
        return;
      }
      this.rotationRestartInFlight = true;
      this.startScreenShare(targetRoom, nextOpts)
        .catch((err: Object): void => {
          CohavoraLogger.warn(LOG_TAG, 'rotationRestart.startScreenShare', err);
        })
        .finally(() => {
          this.rotationRestartInFlight = false;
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
    if (this.rotationChangeListener !== null) {
      try {
        display.off('change', this.rotationChangeListener);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'unregisterRotationObserver', CohavoraLogger.formatSafeError(err as Object));
      }
      this.rotationChangeListener = null;
    }
  }

  public async startScreenShare(
    roomHandle: number,
    options: ScreenShareOptions = createDefaultScreenShareOptions()
  ): Promise<string> {
    if (this.starting) {
      return '';
    }
    this.stopScreenShare();
    this.lastFailureReason = ScreenShareFailureReason.NONE;
    if (OhosScreenShareManager.isEmulatorDevice()) {
      this.lastFailureReason = ScreenShareFailureReason.EMULATOR_UNSUPPORTED;
      return '';
    }
    const generation: number = this.generation;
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
      const consent = new Promise<boolean>((resolve) => { this.finishPending = resolve; });
      this.nativeCaptureHandle = KernelNativeBridge.screenCaptureCreate({
        width: options.frameWidth, height: options.frameHeight, fps: fps,
        captureSystemAudio: options.captureSystemAudio, audioSampleRate: 48000, audioChannels: 2, displayId: 0,
        excludeWindowIds: this.excludeWindowIds.slice()
      }, this.videoSourceHandle, this.audioSourceHandle, '', (state: number, error: number): void => {
        if (generation !== this.generation) return;
        if (error === 0 && state === 0 && !this.publishedTrackSid) {
          this.clearWatchdog();
          this.finishPending?.(true);
          this.finishPending = null;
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
          this.clearWatchdog();
          const wasSharing: boolean = this.sharing;
          if (!wasSharing && this.lastFailureReason === ScreenShareFailureReason.NONE) {
            this.lastFailureReason = state === 1
              ? ScreenShareFailureReason.CANCELED
              : ScreenShareFailureReason.NATIVE_ERROR;
          }
          this.stopScreenShare();
          if (wasSharing) {
            this.onStopped(roomHandle);
          }
        }
      });
      this.armWatchdog(20000, generation, () => {
        if (this.lastFailureReason === ScreenShareFailureReason.NONE) {
          this.lastFailureReason = ScreenShareFailureReason.TIMEOUT;
        }
        this.finishPending?.(false);
        this.finishPending = null;
      });
      if (!this.nativeCaptureHandle || !KernelNativeBridge.screenCaptureStart(this.nativeCaptureHandle)) {
        if (this.lastFailureReason === ScreenShareFailureReason.NONE) {
          this.lastFailureReason = ScreenShareFailureReason.NATIVE_ERROR;
        }
        return '';
      }
      if (!await consent || generation !== this.generation) {
        if (this.lastFailureReason === ScreenShareFailureReason.NONE) {
          this.lastFailureReason = ScreenShareFailureReason.NATIVE_ERROR;
        }
        return '';
      }
      this.clearWatchdog();
      const videoOptions: NativePublishVideoOptions = {
        name: 'screen', source: KernelTrackSource.SCREEN_SHARE, width: options.frameWidth,
        height: options.frameHeight, fps: fps, maxBitrateBps: options.highClarityMode ? 2500000 : 1400000,
        simulcast: false, videoCodec: this.preferredVideoCodec, frameMetadataFlags: this.frameMetadataFlags
      };
      const publication = new Promise<boolean>((resolve) => { this.finishPending = resolve; });
      this.armWatchdog(5000, generation, () => {
        if (this.lastFailureReason === ScreenShareFailureReason.NONE) {
          this.lastFailureReason = ScreenShareFailureReason.TIMEOUT;
        }
        this.finishPending?.(false);
        this.finishPending = null;
      });
      let confirmedVideoSid: string = '';
      this.publishedTrackSid = KernelNativeBridge.roomPublishVideoTrack(
        roomHandle,
        this.videoSourceHandle,
        videoOptions,
        (ok: boolean, trackSid: string): void => {
          if (generation === this.generation) {
            this.clearWatchdog();
            if (ok && trackSid.length > 0) {
              confirmedVideoSid = trackSid;
            } else if (this.lastFailureReason === ScreenShareFailureReason.NONE) {
              this.lastFailureReason = ScreenShareFailureReason.PUBLISH_FAILED;
            }
            this.finishPending?.(ok && trackSid.length > 0);
            this.finishPending = null;
          }
        }
      );
      if (!await publication || generation !== this.generation || confirmedVideoSid.length === 0) {
        if (this.lastFailureReason === ScreenShareFailureReason.NONE) {
          this.lastFailureReason = ScreenShareFailureReason.PUBLISH_FAILED;
        }
        return '';
      }
      this.publishedTrackSid = confirmedVideoSid;
      if (this.audioSourceHandle > 0) {
        const audioHandle: number = this.audioSourceHandle;
        const audioOptions: NativePublishAudioOptions = {
          name: 'screen_audio', source: KernelTrackSource.SCREEN_SHARE_AUDIO, dtx: false, red: true
        };
        try {
          const confirmedAudioSid: string = await KernelNativeBridge.roomPublishAudioTrackConfirmed(
            roomHandle,
            audioHandle,
            audioOptions
          );
          if (generation === this.generation && this.audioSourceHandle === audioHandle && confirmedAudioSid.length > 0) {
            this.publishedAudioTrackSid = confirmedAudioSid;
          } else {
            if (confirmedAudioSid.length > 0) {
              try {
                KernelNativeBridge.roomUnpublishTrack(roomHandle, confirmedAudioSid);
              } catch (err) {
                CohavoraLogger.debug(LOG_TAG, 'publishAudio.staleUnpublish', CohavoraLogger.formatSafeError(err as Object));
              }
            }
            this.publishedAudioTrackSid = '';
            if (this.audioSourceHandle === audioHandle) {
              this.audioSourceHandle = 0;
              try {
                KernelNativeBridge.audioSourceDestroy(audioHandle);
              } catch (err) {
                CohavoraLogger.debug(LOG_TAG, 'publishAudio.staleDestroy', CohavoraLogger.formatSafeError(err as Object));
              }
            }
          }
        } catch (err) {
          CohavoraLogger.warn(LOG_TAG, 'startScreenShare.publishAudio', err as Object);
          this.publishedAudioTrackSid = '';
          if (this.audioSourceHandle === audioHandle) {
            this.audioSourceHandle = 0;
            try {
              KernelNativeBridge.audioSourceDestroy(audioHandle);
            } catch (destErr) {
              CohavoraLogger.debug(LOG_TAG, 'publishAudio.errDestroy', CohavoraLogger.formatSafeError(destErr as Object));
            }
          }
        }
      }
      this.sharing = true;
      this.registerDisplayRotationObserver();
      this.onStateChanged?.();
      return this.publishedTrackSid;
    } finally {
      this.clearWatchdog();
      if (generation === this.generation) {
        this.starting = false;
        if (!this.sharing) {
          this.stopScreenShare();
        }
      }
    }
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

  public setPaused(roomHandle: number, paused: boolean): void {
    if (!this.sharing) {
      return;
    }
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
      frameHeight: this.options.frameHeight
    };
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
    ++this.generation;
    this.clearWatchdog();
    this.unregisterDisplayRotationObserver();
    this.finishPending?.(false);
    this.finishPending = null;
    const wasSharing: boolean = this.sharing;
    this.starting = false;
    this.sharing = false;
    this.paused = false;
    this.capturedContentVisible = true;
    const targetRoom: number = this.boundRoomHandle > 0 ? this.boundRoomHandle : roomHandle;

    if (this.nativeCaptureHandle > 0) {
      const cap: number = this.nativeCaptureHandle;
      this.nativeCaptureHandle = 0;
      try {
        KernelNativeBridge.screenCaptureStop(cap);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopScreenShare.stopCap', CohavoraLogger.formatSafeError(err as Object));
      }
      try {
        KernelNativeBridge.screenCaptureDestroy(cap);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopScreenShare.destroyCap', CohavoraLogger.formatSafeError(err as Object));
      }
    }

    if (targetRoom > 0 && this.publishedTrackSid.length > 0) {
      const sid: string = this.publishedTrackSid;
      this.publishedTrackSid = '';
      try {
        KernelNativeBridge.roomUnpublishTrack(targetRoom, sid);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopScreenShare.unpublishVideo', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    if (targetRoom > 0 && this.publishedAudioTrackSid.length > 0) {
      const asid: string = this.publishedAudioTrackSid;
      this.publishedAudioTrackSid = '';
      try {
        KernelNativeBridge.roomUnpublishTrack(targetRoom, asid);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopScreenShare.unpublishAudio', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    this.publishedTrackSid = '';
    this.publishedAudioTrackSid = '';
    this.boundRoomHandle = 0;

    if (this.videoSourceHandle > 0) {
      const h: number = this.videoSourceHandle;
      this.videoSourceHandle = 0;
      try {
        KernelNativeBridge.videoSourceDestroy(h);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopScreenShare.destroyVideo', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    if (this.audioSourceHandle > 0) {
      const ah: number = this.audioSourceHandle;
      this.audioSourceHandle = 0;
      try {
        KernelNativeBridge.audioSourceDestroy(ah);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopScreenShare.destroyAudio', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    if (wasSharing) {
      this.onStateChanged?.();
    }
  }
}
