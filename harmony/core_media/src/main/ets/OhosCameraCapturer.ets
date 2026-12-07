// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { camera } from '@kit.CameraKit';
import { display } from '@kit.ArkUI';
import { common } from '@kit.AbilityKit';
import {
  KernelNativeBridge,
  KernelTrackSource,
  KernelVideoFormat,
  NativePublishVideoOptions,
  NativeVideoSourceConfig
} from 'core_kernel';
import { VideoQualityPreset } from 'core_model';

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

  constructor(context: common.Context) {
    this.context = context;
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

  public hasHardwareCamera(): boolean {
    try {
      const mgr: camera.CameraManager = camera.getCameraManager(this.context);
      return mgr.getSupportedCameras().length > 0;
    } catch (_) {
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

    const pubOpts: NativePublishVideoOptions = {
      name: 'camera',
      source: KernelTrackSource.CAMERA,
      width: dims.width,
      height: dims.height,
      fps: dims.fps,
      maxBitrateBps: dims.maxBitrateBps,
      simulcast: true,
      videoCodec: this.currentVideoCodec
    };
    const trackSid: string = KernelNativeBridge.roomPublishVideoTrack(
      roomHandle,
      srcHandle,
      pubOpts
    );
    this.publishedTrackSid = trackSid;
    this.boundRoomHandle = roomHandle;
    this.active = true;

    try {
      await this.startCameraPipeline(dims.width, dims.height, dims.fps, front);
    } catch (err) {
      await this.stopCapture(roomHandle);
      throw err as Error;
    }
    return trackSid;
  }

  public async switchCamera(roomHandle: number): Promise<string> {
    const nextFront: boolean = !this.frontCamera;
    if (
      this.nativeCameraHandle > 0 &&
      this.active &&
      this.videoSourceHandle > 0 &&
      this.publishedTrackSid.length > 0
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
    return this.startCaptureAndPublish(roomHandle, nextFront, this.currentPreset, this.currentVideoCodec);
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
    } catch (_) {
      return 0;
    }
  }

  private applyCurrentDisplayRotation(): void {
    const deg: number = this.readDisplayRotationDegrees();
    this.displayRotationDeg = deg;
    if (this.nativeCameraHandle > 0) {
      try {
        KernelNativeBridge.cameraCaptureSetDisplayRotation(this.nativeCameraHandle, deg);
      } catch (_) {}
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
    } catch (_) {
      this.displayChangeListener = null;
    }
  }

  private unregisterDisplayRotationObserver(): void {
    if (this.displayChangeListener !== null) {
      try {
        display.off('change', this.displayChangeListener);
      } catch (_) {}
      this.displayChangeListener = null;
    }
  }

  public getVideoSourceHandle(): number {
    return this.videoSourceHandle;
  }

  public async stopCapture(roomHandle: number = 0): Promise<void> {
    this.active = false;
    const targetRoom: number = roomHandle > 0 ? roomHandle : this.boundRoomHandle;

    await this.stopCameraPipeline();

    if (targetRoom > 0 && this.publishedTrackSid.length > 0) {
      const sid: string = this.publishedTrackSid;
      this.publishedTrackSid = '';
      try {
        KernelNativeBridge.roomUnpublishTrack(targetRoom, sid);
      } catch (_) {
        // Room might already be disconnected.
      }
    }
    this.publishedTrackSid = '';
    this.boundRoomHandle = 0;

    if (this.videoSourceHandle > 0) {
      const handle: number = this.videoSourceHandle;
      this.videoSourceHandle = 0;
      try {
        KernelNativeBridge.videoSourceDestroy(handle);
      } catch (_) {
        // Ignore double cleanup.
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
      } catch (_) {}
      try {
        KernelNativeBridge.cameraCaptureDestroy(nativeHandle);
      } catch (_) {}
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
      } catch (_) {}
      try {
        KernelNativeBridge.cameraCaptureDestroy(handle);
      } catch (_) {}
    }
  }
}
