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
    videoCodec: string = 'auto'
  ): Promise<string> {
    await this.stopCapture(roomHandle);
    this.frontCamera = front;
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
      await this.startCameraPipeline(dims.width, dims.height, dims.fps, front);
      if (this.videoSourceHandle !== srcHandle || this.boundRoomHandle !== roomHandle) {
        await this.stopCapture(roomHandle);
        throw new Error('Camera capture cancelled before publish');
      }
      this.publishedTrackSid = `pending_video:${srcHandle}`;
      const confirmedSid: string = await KernelNativeBridge.roomPublishVideoTrackConfirmed(
        roomHandle,
        srcHandle,
        pubOpts
      );
      if (
        this.videoSourceHandle !== srcHandle ||
        this.boundRoomHandle !== roomHandle ||
        confirmedSid.length === 0
      ) {
        await this.stopCapture(roomHandle);
        throw new Error('Camera track publish invalidated before confirmation');
      }
      this.publishedTrackSid = confirmedSid;
      this.active = true;
      return confirmedSid;
    } catch (err) {
      await this.stopCapture(roomHandle);
      throw err as Error;
    }
  }

  public async switchCamera(roomHandle: number, beforeRepublish?: () => void): Promise<string> {
    const prevFront: boolean = this.frontCamera;
    const nextFront: boolean = !prevFront;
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
    try {
      // Republish destroys the old source, so detach while its handle still resolves.
      beforeRepublish?.();
      return await this.startCaptureAndPublish(roomHandle, nextFront, this.currentPreset, this.currentVideoCodec);
    } catch (err) {
      this.frontCamera = prevFront;
      await this.stopCapture(roomHandle);
      throw err as Error;
    }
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

  public async stopCapture(roomHandle: number = 0): Promise<void> {
    this.active = false;
    const targetRoom: number = roomHandle > 0 ? roomHandle : this.boundRoomHandle;
    const sidToUnpublish: string = this.publishedTrackSid;
    const sourceToDestroy: number = this.videoSourceHandle;
    this.publishedTrackSid = '';
    this.boundRoomHandle = 0;
    this.videoSourceHandle = 0;

    await this.stopCameraPipeline();

    if (targetRoom > 0 && sidToUnpublish.length > 0) {
      try {
        KernelNativeBridge.roomUnpublishTrack(targetRoom, sidToUnpublish);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopCapture.unpublish', CohavoraLogger.formatSafeError(err as Object));
      }
    }

    if (sourceToDestroy > 0) {
      try {
        KernelNativeBridge.videoSourceDestroy(sourceToDestroy);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'stopCapture.destroySource', CohavoraLogger.formatSafeError(err as Object));
      }
    }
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

  private async stopCameraPipeline(): Promise<void> {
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
