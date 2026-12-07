// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { deviceInfo } from '@kit.BasicServicesKit';
import {
  KernelNativeBridge,
  KernelTrackSource,
  NativeXComponentMetrics
} from 'core_kernel';

let nextXComponentSeq: number = 0;

export class NativeXComponentController extends XComponentController {
  private readonly onReady: (surfaceId: string) => void;
  private readonly onResized: (surfaceId: string, width: number, height: number) => void;
  private readonly onDestroyed: (surfaceId: string) => void;

  constructor(
    onReady: (surfaceId: string) => void,
    onResized: (surfaceId: string, width: number, height: number) => void,
    onDestroyed: (surfaceId: string) => void
  ) {
    super();
    this.onReady = onReady;
    this.onResized = onResized;
    this.onDestroyed = onDestroyed;
  }

  override onSurfaceCreated(surfaceId: string): void {
    this.onReady(surfaceId);
  }

  override onSurfaceChanged(surfaceId: string, rect: SurfaceRect): void {
    this.onResized(surfaceId, rect.surfaceWidth, rect.surfaceHeight);
  }

  override onSurfaceDestroyed(surfaceId: string): void {
    this.onDestroyed(surfaceId);
  }
}

/**
 * ArkUI XComponent wrapper binding a unique OHNativeWindow surfaceId directly to
 * libcohavora_ohos_napi.so for zero-copy hardware/software RTC frame presentation.
 */
@Component
export struct NativeVideoXComponent {
  @Prop @Watch('onTrackBindingChanged') roomHandle: number = 0;
  @Prop @Watch('onTrackBindingChanged') participantIdentity: string = '';
  @Prop @Watch('onTrackBindingChanged') trackSid: string = '';
  @Prop @Watch('onTrackBindingChanged') trackSource: KernelTrackSource = KernelTrackSource.CAMERA;
  @Prop @Watch('onTrackBindingChanged') isLocalCamera: boolean = false;
  @Prop surfaceComponentId: string = 'cohavora_video_surface';
  @Watch('onMirrorChanged') @Prop mirrorHorizontal: boolean = false;
  @Prop isSecure: boolean = false;
  @Prop placeholderColor: string = '#FF141C27';
  onMetricsSampled?: (metrics: NativeXComponentMetrics) => void;
  onFrameSizeChanged?: (width: number, height: number) => void;
  onFirstFrameRendered?: (bindingKey: string) => void;

  @State private resolvedComponentId: string = 'cohavora_video_surface';
  private surfaceReady: boolean = false;
  private boundRoomHandle: number = 0;
  private boundSurfaceActive: boolean = false;
  private lastAppliedBindingKey: string = '';
  private firstFrameNotified: boolean = false;
  private activeCallbackBindingKey: string = '';

  private xcController: NativeXComponentController = new NativeXComponentController(
    (surfaceId: string) => {
      if (deviceInfo.sdkApiVersion >= 22) {
        try {
          this.xcController.setXComponentSurfaceConfig({ isOpaque: true });
        } catch (_) {}
      }
      try {
        KernelNativeBridge.attachXComponentSurface(this.resolvedComponentId, surfaceId);
      } catch (_) {}
      this.surfaceReady = true;
      this.bindCurrentTrack(true);
    },
    (_surfaceId: string, width: number, height: number) => {
      try {
        KernelNativeBridge.updateXComponentSurfaceSize(this.resolvedComponentId, width, height);
      } catch (_) {}
    },
    (_surfaceId: string) => {
      this.surfaceReady = false;
      this.unbindSurface(this.resolvedComponentId);
      try {
        KernelNativeBridge.detachXComponentSurface(this.resolvedComponentId);
      } catch (_) {}
    }
  );

  aboutToAppear(): void {
    if (this.surfaceComponentId.length > 0 && this.surfaceComponentId !== 'cohavora_video_surface') {
      this.resolvedComponentId = this.surfaceComponentId;
    } else {
      nextXComponentSeq += 1;
      const base: string = this.surfaceComponentId.length > 0 ? this.surfaceComponentId : 'cohavora_video_surface';
      this.resolvedComponentId = `${base}_${nextXComponentSeq}`;
    }
  }

  onTrackBindingChanged(): void {
    this.bindCurrentTrack(false);
  }

  onMirrorChanged(): void {
    if (this.surfaceReady && this.resolvedComponentId.length > 0) {
      KernelNativeBridge.setXComponentRenderOptions(this.resolvedComponentId, this.mirrorHorizontal, true);
    }
  }

  aboutToDisappear(): void {
    this.surfaceReady = false;
    this.unbindSurface(this.resolvedComponentId);
    try {
      KernelNativeBridge.detachXComponentSurface(this.resolvedComponentId);
    } catch (_) {}
    try {
      KernelNativeBridge.unregisterXComponentSurface(this.resolvedComponentId);
    } catch (_) {}
  }

  private buildBindingKey(): string {
    return `${this.resolvedComponentId}|${this.roomHandle}|${this.participantIdentity}|${this.trackSid}|` +
      `${this.trackSource}|${this.isLocalCamera}|${this.mirrorHorizontal}`;
  }

  private bindCurrentTrack(force: boolean = false): void {
    if (!this.surfaceReady || this.resolvedComponentId.length === 0) {
      return;
    }
    if (!this.isLocalCamera && (this.roomHandle <= 0 || this.participantIdentity.length === 0)) {
      return;
    }
    const bindingKey: string = this.buildBindingKey();
    if (!force && this.boundSurfaceActive && bindingKey === this.lastAppliedBindingKey) {
      return;
    }
    this.firstFrameNotified = false;
    this.activeCallbackBindingKey = bindingKey;
    try {
      KernelNativeBridge.setXComponentRenderOptions(
        this.resolvedComponentId,
        this.mirrorHorizontal,
        true
      );
      const capturedKey: string = bindingKey;
      KernelNativeBridge.setXComponentFrameSizeCallback(
        this.resolvedComponentId,
        (w: number, h: number): void => {
          if (!this.surfaceReady || capturedKey !== this.activeCallbackBindingKey) {
            return;
          }
          if (w > 0 && h > 0 && !this.firstFrameNotified) {
            this.firstFrameNotified = true;
            this.onFirstFrameRendered?.(capturedKey);
          }
          this.onFrameSizeChanged?.(w, h);
        }
      );
      KernelNativeBridge.bindXComponentSurface(
        this.roomHandle,
        this.resolvedComponentId,
        this.participantIdentity,
        this.trackSid,
        this.trackSource,
        this.isLocalCamera
      );
      this.boundRoomHandle = this.roomHandle;
      this.boundSurfaceActive = true;
      this.lastAppliedBindingKey = bindingKey;
      if (this.onMetricsSampled !== undefined) {
        const metrics: NativeXComponentMetrics =
          KernelNativeBridge.getXComponentRenderMetrics(this.resolvedComponentId);
        this.onMetricsSampled(metrics);
      }
    } catch (_) {}
  }

  private unbindSurface(componentId: string): void {
    this.lastAppliedBindingKey = '';
    this.firstFrameNotified = false;
    this.activeCallbackBindingKey = '';
    if ((!this.boundSurfaceActive && this.boundRoomHandle <= 0) || componentId.length === 0) {
      return;
    }
    const targetRoom: number = this.boundRoomHandle;
    this.boundRoomHandle = 0;
    this.boundSurfaceActive = false;
    try {
      KernelNativeBridge.setXComponentFrameSizeCallback(componentId, null);
    } catch (_) {}
    try {
      KernelNativeBridge.unbindXComponentSurface(targetRoom, componentId);
    } catch (_) {}
  }

  build() {
    Stack({ alignContent: Alignment.Center }) {
      if (deviceInfo.sdkApiVersion >= 24) {
        XComponent({
          type: XComponentType.SURFACE,
          controller: this.xcController
        })
          .width('100%')
          .height('100%')
          .enableSecure(this.isSecure)
          .hdrBrightness(1.0, HdrType.AIHDR)
      } else {
        XComponent({
          type: XComponentType.SURFACE,
          controller: this.xcController
        })
          .width('100%')
          .height('100%')
          .enableSecure(this.isSecure)
          .hdrBrightness(1.0)
      }
    }
    .width('100%')
    .height('100%')
    .backgroundColor(this.placeholderColor)
    .clip(true)
  }
}
