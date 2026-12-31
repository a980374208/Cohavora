// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { deviceInfo } from '@kit.BasicServicesKit';
import {
  CohavoraLogger,
  KernelNativeBridge,
  KernelTrackSource,
  NativeXComponentMetrics
} from 'core_kernel';

const LOG_TAG: string = 'NativeVideoXComponent';

export interface AggregateXComponentRenderStats {
  boundCount: number;
  renderedFrames: number;
  droppedFrames: number;
  surfaceIds: Array<string>;
}

const activeBoundSurfaceIds: Set<string> = new Set<string>();

export function getActiveBoundXComponentSurfaceIds(): Array<string> {
  const out: Array<string> = [];
  activeBoundSurfaceIds.forEach((sid: string): void => {
    out.push(sid);
  });
  return out;
}

export function getAggregateBoundXComponentRenderStats(): AggregateXComponentRenderStats {
  const surfaceIds: Array<string> = [];
  let boundCount: number = 0;
  let renderedFrames: number = 0;
  let droppedFrames: number = 0;
  activeBoundSurfaceIds.forEach((sid: string): void => {
    surfaceIds.push(sid);
    try {
      const m: NativeXComponentMetrics = KernelNativeBridge.getXComponentRenderMetrics(sid);
      if (m.bound) {
        boundCount += 1;
      }
      renderedFrames += m.renderedFrames;
      droppedFrames += m.droppedFrames;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'getAggregateStats.surface', err as Object);
    }
  });
  if (surfaceIds.length === 0) {
    try {
      const fallback: NativeXComponentMetrics = KernelNativeBridge.getAggregateXComponentRenderMetrics();
      boundCount = fallback.activeSurfaces;
      renderedFrames = fallback.renderedFrames;
      droppedFrames = fallback.droppedFrames;
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'getAggregateStats.fallback', err as Object);
    }
  }
  return {
    boundCount: boundCount,
    renderedFrames: renderedFrames,
    droppedFrames: droppedFrames,
    surfaceIds: surfaceIds
  };
}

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
  private currentSurfaceId: string = '';
  private boundRoomHandle: number = 0;
  private boundSurfaceActive: boolean = false;
  private lastAppliedBindingKey: string = '';
  private firstFrameNotified: boolean = false;
  private activeCallbackBindingKey: string = '';
  private disposed: boolean = false;
  private rebindScheduled: boolean = false;
  private frameSizeCallbackRegistered: boolean = false;

  private xcController: NativeXComponentController = new NativeXComponentController(
    (surfaceId: string) => {
      if (this.disposed || surfaceId.length === 0) {
        return;
      }
      if (surfaceId !== this.currentSurfaceId) this.retireSurface();
      this.currentSurfaceId = surfaceId;
      if (deviceInfo.sdkApiVersion >= 22) {
        try {
          this.xcController.setXComponentSurfaceConfig({ isOpaque: true });
        } catch (err) {
          CohavoraLogger.debug(LOG_TAG, 'setSurfaceConfig', CohavoraLogger.formatSafeError(err as Object));
        }
      }
      this.rebindScheduled = false;
      this.bindCurrentTrack(true);
    },
    (surfaceId: string, width: number, height: number) => {
      if (this.disposed || surfaceId !== this.currentSurfaceId) return;
      if (!this.surfaceReady) this.bindCurrentTrack(false);
      if (!this.surfaceReady) {
        return;
      }
      try {
        KernelNativeBridge.updateXComponentSurfaceSize(this.resolvedComponentId, width, height);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'updateSurfaceSize', CohavoraLogger.formatSafeError(err as Object));
      }
    },
    (surfaceId: string) => {
      if (surfaceId === this.currentSurfaceId) this.retireSurface();
    }
  );

  aboutToAppear(): void {
    this.disposed = false;
    this.rebindScheduled = false;
    nextXComponentSeq += 1;
    const trimmed: string = this.surfaceComponentId.trim();
    const base: string = trimmed.length > 0 ? trimmed : 'cohavora_video_surface';
    this.resolvedComponentId = `${base}_${nextXComponentSeq}`;
  }

  onTrackBindingChanged(): void {
    if (this.disposed || this.currentSurfaceId.length === 0) {
      return;
    }
    if (this.boundSurfaceActive && this.buildBindingKey() === this.lastAppliedBindingKey) {
      return;
    }
    this.firstFrameNotified = false;
    this.activeCallbackBindingKey = '';
    if (!this.rebindScheduled) {
      this.rebindScheduled = true;
      Promise.resolve().then(() => {
        this.rebindScheduled = false;
        if (!this.disposed && this.currentSurfaceId.length > 0) {
          this.bindCurrentTrack(false);
        }
      });
    }
  }

  onMirrorChanged(): void {
    if (this.surfaceReady && this.resolvedComponentId.length > 0) {
      KernelNativeBridge.setXComponentRenderOptions(this.resolvedComponentId, this.mirrorHorizontal, true);
    }
  }

  aboutToDisappear(): void {
    this.disposed = true;
    this.rebindScheduled = false;
    this.retireSurface();
    try {
      KernelNativeBridge.unregisterXComponentSurface(this.resolvedComponentId);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'unregisterSurface.disappear', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  private retireSurface(): void {
    this.currentSurfaceId = '';
    if (!this.surfaceReady) return;
    this.surfaceReady = false;
    this.unbindSurface(this.resolvedComponentId);
    if (this.frameSizeCallbackRegistered) {
      try {
        KernelNativeBridge.setXComponentFrameSizeCallback(this.resolvedComponentId, null);
      } catch (err) {
        CohavoraLogger.debug(LOG_TAG, 'clearFrameSizeCallback.disappear', CohavoraLogger.formatSafeError(err as Object));
      }
      this.frameSizeCallbackRegistered = false;
    }
    try {
      KernelNativeBridge.detachXComponentSurface(this.resolvedComponentId);
    } catch (err) {
      CohavoraLogger.debug(LOG_TAG, 'detachSurface.disappear', CohavoraLogger.formatSafeError(err as Object));
    }
  }

  private buildBindingKey(): string {
    return `${this.resolvedComponentId}|${this.roomHandle}|${this.participantIdentity}|${this.trackSid}|` +
      `${this.trackSource}|${this.isLocalCamera}|${this.mirrorHorizontal}`;
  }

  private bindCurrentTrack(force: boolean = false): void {
    const surfaceId = this.currentSurfaceId;
    const componentId = this.resolvedComponentId;
    if (this.disposed || surfaceId.length === 0 || componentId.length === 0) {
      return;
    }
    try {
      if (!this.surfaceReady) {
        this.surfaceReady = KernelNativeBridge.attachXComponentSurface(componentId, surfaceId);
        if (!this.surfaceReady) return;
      }
      if (!this.frameSizeCallbackRegistered) {
        KernelNativeBridge.setXComponentFrameSizeCallback(componentId, (w: number, h: number): void => {
          const activeKey: string = this.activeCallbackBindingKey;
          if (this.disposed || !this.surfaceReady || activeKey.length === 0 ||
            this.currentSurfaceId !== surfaceId || this.resolvedComponentId !== componentId) return;
          if (w > 0 && h > 0 && !this.firstFrameNotified) {
            this.firstFrameNotified = true;
            this.onFirstFrameRendered?.(activeKey);
          }
          this.onFrameSizeChanged?.(w, h);
        });
        this.frameSizeCallbackRegistered = true;
      }
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'attachSurface', err as Object);
      return;
    }
    if (!this.isLocalCamera && (this.roomHandle <= 0 || this.participantIdentity.length === 0)) {
      if (this.boundSurfaceActive) {
        this.unbindSurface(this.resolvedComponentId);
      }
      return;
    }
    const bindingKey: string = this.buildBindingKey();
    if (!force && this.boundSurfaceActive && bindingKey === this.lastAppliedBindingKey &&
      this.activeCallbackBindingKey === bindingKey) {
      return;
    }
    this.firstFrameNotified = false;
    this.activeCallbackBindingKey = '';
    try {
      KernelNativeBridge.setXComponentRenderOptions(
        this.resolvedComponentId,
        this.mirrorHorizontal,
        true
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
      this.activeCallbackBindingKey = bindingKey;
      activeBoundSurfaceIds.add(this.resolvedComponentId);
      if (this.onMetricsSampled !== undefined) {
        const metrics: NativeXComponentMetrics =
          KernelNativeBridge.getXComponentRenderMetrics(this.resolvedComponentId);
        this.onMetricsSampled(metrics);
      }
    } catch (err) {
      if (this.activeCallbackBindingKey.length === 0) this.unbindSurface(componentId);
      CohavoraLogger.warn(LOG_TAG, 'bindCurrentTrack', err as Object);
    }
  }

  private unbindSurface(componentId: string): void {
    this.lastAppliedBindingKey = '';
    this.firstFrameNotified = false;
    this.activeCallbackBindingKey = '';
    if (componentId.length > 0) {
      activeBoundSurfaceIds.delete(componentId);
    }
    if ((!this.boundSurfaceActive && this.boundRoomHandle <= 0) || componentId.length === 0) {
      return;
    }
    const targetRoom: number = this.boundRoomHandle;
    this.boundRoomHandle = 0;
    this.boundSurfaceActive = false;
    try {
      KernelNativeBridge.unbindXComponentSurface(targetRoom, componentId);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'unbindSurface', err as Object);
    }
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
