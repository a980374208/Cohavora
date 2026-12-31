// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { camera } from '@kit.CameraKit';
import { display } from '@kit.ArkUI';
import { abilityAccessCtrl, bundleManager, common, Permissions } from '@kit.AbilityKit';
import {
  CohavoraLogger,
  KernelNativeBridge,
  KernelTrackSource,
  KernelVideoFormat,
  NativePublishVideoOptions,
  NativeVideoSourceConfig
} from 'core_kernel';
import { VideoQualityPreset } from 'core_model';
import { MeetingRetirement } from './MeetingSessionTasks';

const LOG_TAG: string = 'OhosCameraCapturer';

export interface CameraCaptureDimensions {
  width: number;
  height: number;
  fps: number;
  maxBitrateBps: number;
}

export function dimensionsForPreset(preset: VideoQualityPreset): CameraCaptureDimensions {
  switch (preset) {
    case VideoQualityPreset.LOW_360P:
      return { width: 640, height: 360, fps: 15, maxBitrateBps: 500000 };
    case VideoQualityPreset.MEDIUM_540P:
      return { width: 960, height: 540, fps: 24, maxBitrateBps: 1000000 };
    case VideoQualityPreset.FULL_HD_1080P:
      return { width: 1920, height: 1080, fps: 30, maxBitrateBps: 2500000 };
    default:
      return { width: 1280, height: 720, fps: 24, maxBitrateBps: 1500000 };
  }
}

/**
 * HarmonyOS native camera video capturer feeding frames into
 * KernelNativeBridge videoSource for C11 WebRTC/LiveKit publishing.
 */
export class OhosCameraCapturer {
  private readonly context: common.Context;
  private nativeCameraHandle: number = 0;
  private videoSourceHandle: number = 0;
  private publishedTrackSid: string = '';
  private boundRoomHandle: number = 0;
  private frontCamera: boolean = true;
  private active: boolean = false;
  private operation: number = 0;
  private retirement: Promise<void> | null = null;
  private currentPreset: VideoQualityPreset = VideoQualityPreset.HD_720P;
  private currentVideoCodec: string = 'auto';
  private frameMetadataFlags: number = 0;

  constructor(context: common.Context) {
    this.context = context;
  }

  public static async ensureCameraPermission(context: common.Context): Promise<boolean> {
    try {
      const appInfo: bundleManager.ApplicationInfo = bundleManager.getBundleInfoForSelfSync(
        bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_APPLICATION
      ).appInfo;
      const atManager: abilityAccessCtrl.AtManager = abilityAccessCtrl.createAtManager();
      const perm: Permissions = 'ohos.permission.CAMERA';
      const status: abilityAccessCtrl.GrantStatus = atManager.checkAccessTokenSync(
        appInfo.accessTokenId,
        perm
      );
      if (status === abilityAccessCtrl.GrantStatus.PERMISSION_GRANTED) {
        return true;
      }
      const reqResult = await atManager.requestPermissionsFromUser(
        context as common.UIAbilityContext,
        [perm]
      );
      return reqResult.authResults.length > 0 && reqResult.authResults[0] === 0;
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'ensureCameraPermission', CohavoraLogger.formatSafeError(err as Object));
      return false;
    }
  }

  public isActive(): boolean {
    return this.active;
  }

  public isFrontCamera(): boolean {
    return this.frontCamera;
  }

  public getPublishedTrackSid(): string {
    return this.publishedTrackSid;
  }

  public updatePublishedTrackSid(sid: string): void {
    if (this.active && sid.trim().length > 0) {
      this.publishedTrackSid = sid.trim();
    }
  }

  public clearPublishedTrackSid(): void {
    this.publishedTrackSid = '';
  }

  public setFrameMetadataFlags(flags: number): void {
    this.frameMetadataFlags = flags > 0 ? (flags & 0xFF) : 0;
  }

  public hasHardwareCamera(): boolean {
    try {
      const mgr: camera.CameraManager = camera.getCameraManager(this.context);
      return mgr.getSupportedCameras().length > 0;
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'hasHardwareCamera', CohavoraLogger.formatSafeError(err as Object));
      return false;
    }
  }

  public async startCaptureAndPublish(
    roomHandle: number,
    front: boolean = true,
    preset: VideoQualityPreset = VideoQualityPreset.HD_720P,
    videoCodec: string = 'auto',
    mayPublish?: () => boolean
  ): Promise<string> {
    const request: number = ++this.operation;
    if (this.hasConfirmedTrack()) {
      await this.retireConfirmedTrack();
      if (request !== this.operation || (mayPublish !== undefined && !mayPublish())) {
        throw new Error('Camera replacement cancelled');
      }
    } else {
      this.releaseCapture(roomHandle);
    }
    this.currentPreset = preset;
    this.currentVideoCodec = videoCodec.trim().length > 0 ? videoCodec.trim().toLowerCase() : 'auto';

    const dims: CameraCaptureDimensions = dimensionsForPreset(preset);
    const srcConfig: NativeVideoSourceConfig = {
      width: dims.width,
      height: dims.height,
      fps: dims.fps,
      format: KernelVideoFormat.NV21
    };
    const srcHandle: number = KernelNativeBridge.videoSourceCreate(srcConfig);
    this.videoSourceHandle = srcHandle;
    this.boundRoomHandle = roomHandle;
    this.active = false;
    const ownsSource = (): boolean => this.videoSourceHandle === srcHandle && this.boundRoomHandle === roomHandle;

    const pubOpts: NativePublishVideoOptions = {
      name: 'camera',
      source: KernelTrackSource.CAMERA,
      width: dims.width,
      height: dims.height,
      fps: dims.fps,
      maxBitrateBps: dims.maxBitrateBps,
      simulcast: true,
      videoCodec: this.currentVideoCodec,
      frameMetadataFlags: this.frameMetadataFlags
    };

    try {
      KernelNativeBridge.videoSourceMuteOnReconnect(srcHandle);
      await this.startCameraPipeline(dims.width, dims.height, dims.fps, front);
      if (!ownsSource() || (mayPublish !== undefined && !mayPublish())) {
        throw new Error('Camera capture cancelled before publish');
      }
      this.publishedTrackSid = `pending_video:${srcHandle}`;
      const confirmedSid: string = await KernelNativeBridge.roomPublishVideoTrackConfirmed(
        roomHandle,
        srcHandle,
        pubOpts
      );
      if (!ownsSource() || confirmedSid.length === 0) {
        throw new Error('Camera track publish invalidated before confirmation');
      }
      this.publishedTrackSid = confirmedSid;
      this.frontCamera = front;
      this.active = true;
      return confirmedSid;
    } catch (err) {
      if (ownsSource()) this.releaseCapture(roomHandle);
      throw err as Error;
    }
  }

  public async switchCamera(
    roomHandle: number, beforeRepublish?: () => void, mayPublish?: () => boolean
  ): Promise<string> {
    if (this.boundRoomHandle !== roomHandle) return '';
    const nextFront: boolean = !this.frontCamera;
    if (
      this.nativeCameraHandle > 0 &&
      this.active &&
      this.videoSourceHandle > 0 &&
      this.publishedTrackSid.length > 0 &&
      !this.publishedTrackSid.startsWith('pending_')
    ) {
      const switched: boolean = KernelNativeBridge.cameraCaptureSwitchFacing(
        this.nativeCameraHandle,
        nextFront
      );
      if (switched) {
        this.frontCamera = nextFront;
        this.applyCurrentDisplayRotation();
        return this.publishedTrackSid;
      }
    }
    // Republish destroys the old source, so detach while its handle still resolves.
    beforeRepublish?.();
    return this.startCaptureAndPublish(roomHandle, nextFront, this.currentPreset, this.currentVideoCodec, mayPublish);
  }

  private displayRotationDeg: number = 0;
  private displayChangeListener: ((displayId: number) => void) | null = null;

  private readDisplayRotationDegrees(): number {
    try {
      const d = display.getDefaultDisplaySync();
      const rot: number = d.rotation;
      if (rot === 1) return 90;
      if (rot === 2) return 180;
      if (rot === 3) return 270;
      return 0;
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'readDisplayRotation', CohavoraLogger.formatSafeError(err as Object));
      return 0;
    }
  }

  private applyCurrentDisplayRotation(): void {
    const deg: number = this.readDisplayRotationDegrees();
    this.displayRotationDeg = deg;
    if (this.nativeCameraHandle > 0) {
      try {
        KernelNativeBridge.cameraCaptureSetDisplayRotation(this.nativeCameraHandle, deg);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'applyDisplayRotation', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }

  private registerDisplayRotationObserver(): void {
    this.applyCurrentDisplayRotation();
    if (this.displayChangeListener !== null) {
      return;
    }
    const listener = (_displayId: number): void => {
      this.applyCurrentDisplayRotation();
    };
    this.displayChangeListener = listener;
    try {
      display.on('change', listener);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'registerDisplayObserver', CohavoraLogger.formatSafeError(err as Object));
      this.displayChangeListener = null;
    }
  }

  private unregisterDisplayRotationObserver(): void {
    if (this.displayChangeListener !== null) {
      try {
        display.off('change', this.displayChangeListener);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'unregisterDisplayObserver', CohavoraLogger.formatSafeError(err as Object));
      }
      this.displayChangeListener = null;
    }
  }

  public getVideoSourceHandle(): number {
    return this.videoSourceHandle;
  }

  private hasConfirmedTrack(): boolean {
    return this.publishedTrackSid.length > 0 && !this.publishedTrackSid.startsWith('pending_');
  }

  private retireConfirmedTrack(): Promise<void> {
    if (this.retirement !== null) return this.retirement;
    const room = this.boundRoomHandle;
    const source = this.videoSourceHandle;
    this.active = false;
    this.stopCameraPipeline();
    const pending: Promise<void> = KernelNativeBridge.roomRetireVideoTrackConfirmed(room, source)
      .then((ok: boolean): void => {
        if (!ok || this.videoSourceHandle !== source || this.boundRoomHandle !== room) {
          throw new Error('Camera retirement not confirmed');
        }
        this.publishedTrackSid = '';
        this.releaseCapture(room);
      }).finally((): void => {
        if (this.retirement === pending) this.retirement = null;
      });
    this.retirement = pending;
    return pending;
  }

  public async stopCapture(roomHandle: number = 0, leaving: boolean = false): Promise<void> {
    if (roomHandle > 0 && this.boundRoomHandle > 0 && roomHandle !== this.boundRoomHandle) return;
    ++this.operation;
    if (!leaving && this.hasConfirmedTrack()) {
      // A failed handoff has already stopped the device. Preserve the source
      // for the next explicit open instead of retrying during error cleanup.
      if (this.active || this.retirement !== null) {
        try {
          await this.retireConfirmedTrack();
        } catch (err) {
          // The retained SID is the stop failure signal for applyCameraIntent.
          // Cleanup must not replace an earlier publish or unmute failure.
          CohavoraLogger.warn(LOG_TAG, 'stopCapture.retire', err as Object);
        }
      }
      return;
    }
    if (this.retirement !== null) this.publishedTrackSid = '';
    this.releaseCapture(roomHandle);
  }

  private releaseCapture(roomHandle: number): void {
    this.active = false;
    const targetRoom: number = this.boundRoomHandle > 0 ? this.boundRoomHandle : roomHandle;
    const sidToUnpublish: string = this.publishedTrackSid;
    const sourceToDestroy: number = this.videoSourceHandle;
    this.publishedTrackSid = '';
    this.boundRoomHandle = 0;
    this.videoSourceHandle = 0;

    const cleanup = new MeetingRetirement();
    cleanup.release('pipeline', () => this.stopCameraPipeline());
    cleanup.releaseTrack('camera', targetRoom, sourceToDestroy, sidToUnpublish,
      KernelNativeBridge.roomUnpublishTrack, KernelNativeBridge.videoSourceDestroy);
    if (cleanup.failed.length > 0) CohavoraLogger.warn(LOG_TAG, 'releaseCapture', cleanup.failed.join(','));
  }

  private async startCameraPipeline(
    width: number,
    height: number,
    fps: number,
    front: boolean
  ): Promise<void> {
    let nativeHandle: number = 0;
    let startErr: Error | null = null;
    try {
      nativeHandle = KernelNativeBridge.cameraCaptureCreate(
        {
          width: width,
          height: height,
          fps: fps,
          frontCamera: front
        },
        this.videoSourceHandle,
        (_stateCode: number, _errorCode: number): void => {}
      );
      if (nativeHandle > 0 && KernelNativeBridge.cameraCaptureStart(nativeHandle)) {
        this.nativeCameraHandle = nativeHandle;
        this.registerDisplayRotationObserver();
        return;
      }
      startErr = new Error('Native camera capture pipeline failed to start');
    } catch (err) {
      startErr = err as Error;
    }
    if (nativeHandle > 0) {
      try {
        KernelNativeBridge.cameraCaptureStop(nativeHandle);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'startPipeline.cleanupStop', CohavoraLogger.formatSafeError(err as Object));
      }
      try {
        KernelNativeBridge.cameraCaptureDestroy(nativeHandle);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'startPipeline.cleanupDestroy', CohavoraLogger.formatSafeError(err as Object));
      }
    }
    this.nativeCameraHandle = 0;
    throw startErr !== null ? startErr : new Error('Native camera capture unavailable');
  }

  private stopCameraPipeline(): void {
    this.unregisterDisplayRotationObserver();
    if (this.nativeCameraHandle > 0) {
      const handle: number = this.nativeCameraHandle;
      this.nativeCameraHandle = 0;
      try {
        KernelNativeBridge.cameraCaptureStop(handle);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopPipeline.stop', CohavoraLogger.formatSafeError(err as Object));
      }
      try {
        KernelNativeBridge.cameraCaptureDestroy(handle);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopPipeline.destroy', CohavoraLogger.formatSafeError(err as Object));
      }
    }
  }
}
