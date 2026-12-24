// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { ShareViewportMath, ViewportTransformState } from 'core_model';

@Builder
function emptyZoomViewportContent(): void {}

/**
 * Pinch-to-zoom + pan + double-tap reset viewport container for screen share and whiteboard stages.
 */
@Component
export struct ZoomableShareViewportContainer {
  @BuilderParam content: () => void = emptyZoomViewportContent;
  @BuilderParam overlayContent: () => void = emptyZoomViewportContent;
  @Prop overlayPassThrough: boolean = false;
  @Prop zoomEnabled: boolean = true;
  @Prop stageTag: string = '';
  @Prop contentWidth: number = 0;
  @Prop contentHeight: number = 0;
  @Prop @Watch('onResetKeyChanged') resetKey: string = '';
  onTransformChanged?: (state: ViewportTransformState) => void;

  @State scaleValue: number = 1.0;
  @State offsetX: number = 0;
  @State offsetY: number = 0;
  @State private viewportWidth: number = 0;
  @State private viewportHeight: number = 0;
  private baseScale: number = 1.0;
  private baseOffsetX: number = 0;
  private baseOffsetY: number = 0;
  private lastResetKey: string = '';

  aboutToAppear(): void {
    this.lastResetKey = this.resetKey;
  }

  onResetKeyChanged(): void {
    if (this.resetKey !== this.lastResetKey) {
      this.lastResetKey = this.resetKey;
      this.resetZoom();
    }
  }

  private applyState(next: ViewportTransformState): void {
    this.scaleValue = next.scale;
    this.offsetX = next.offsetX;
    this.offsetY = next.offsetY;
    if (this.onTransformChanged !== undefined) {
      this.onTransformChanged(next);
    }
  }

  public resetZoom(): void {
    this.baseScale = 1.0;
    this.baseOffsetX = 0;
    this.baseOffsetY = 0;
    const reset: ViewportTransformState = { scale: 1.0, offsetX: 0, offsetY: 0 };
    this.applyState(reset);
  }

  build() {
    Stack({ alignContent: Alignment.Center }) {
      Column() {
        this.content()
      }
      .width('100%')
      .height('100%')
      .scale({ x: this.scaleValue, y: this.scaleValue, centerX: '50%', centerY: '50%' })
      .translate({ x: this.offsetX, y: this.offsetY })

      if (this.viewportWidth > 0 && this.viewportHeight > 0) {
        Column() {
          this.overlayContent()
        }
        .width(ShareViewportMath.computeFitRect(
          this.viewportWidth,
          this.viewportHeight,
          this.contentWidth,
          this.contentHeight
        ).width)
        .height(ShareViewportMath.computeFitRect(
          this.viewportWidth,
          this.viewportHeight,
          this.contentWidth,
          this.contentHeight
        ).height)
        .scale({ x: this.scaleValue, y: this.scaleValue, centerX: '50%', centerY: '50%' })
        .translate({ x: this.offsetX, y: this.offsetY })
        .hitTestBehavior(this.overlayPassThrough ? HitTestMode.None : HitTestMode.Default)
      }
      if (this.scaleValue > 1.05) {
        Text(`${this.scaleValue.toFixed(1)}×`)
          .fontSize(11)
          .fontWeight(FontWeight.Bold)
          .fontColor('#FFFFFFFF')
          .padding({ left: 10, right: 10, top: 4, bottom: 4 })
          .borderRadius(999)
          .backgroundColor('#B30F172A')
          .position({ x: 12, y: 12 })
          .onClick(() => {
            this.resetZoom();
          })
      }
    }
    .id(this.stageTag.length > 0 ? this.stageTag : undefined)
    .width('100%')
    .height('100%')
    .clip(true)
    .onSizeChange((_oldSize: SizeOptions, newSize: SizeOptions) => {
      const nextW: number = typeof newSize.width === 'number' ? newSize.width : Number(newSize.width);
      const nextH: number = typeof newSize.height === 'number' ? newSize.height : Number(newSize.height);
      if (Number.isNaN(nextW) || Number.isNaN(nextH)) {
        return;
      }
      this.viewportWidth = nextW;
      this.viewportHeight = nextH;
      const clamped: ViewportTransformState = ShareViewportMath.clampOffsetsForFit(
        this.scaleValue,
        this.offsetX,
        this.offsetY,
        this.viewportWidth,
        this.viewportHeight,
        this.contentWidth,
        this.contentHeight
      );
      this.applyState(clamped);
    })
    .gesture(
      GestureGroup(
        GestureMode.Parallel,
        PinchGesture({ fingers: 2 })
          .onActionStart(() => {
            this.baseScale = this.scaleValue;
          })
          .onActionUpdate((event: GestureEvent) => {
            if (!this.zoomEnabled) {
              return;
            }
            const candidateScale: number = ShareViewportMath.clampScale(this.baseScale * event.scale);
            const next: ViewportTransformState = ShareViewportMath.clampOffsetsForFit(
              candidateScale,
              this.offsetX,
              this.offsetY,
              this.viewportWidth,
              this.viewportHeight,
              this.contentWidth,
              this.contentHeight
            );
            this.applyState(next);
          }),
        PanGesture({ fingers: 1 })
          .onActionStart(() => {
            this.baseOffsetX = this.offsetX;
            this.baseOffsetY = this.offsetY;
          })
          .onActionUpdate((event: GestureEvent) => {
            if (!this.zoomEnabled || this.scaleValue <= 1.001) {
              return;
            }
            const next: ViewportTransformState = ShareViewportMath.clampOffsetsForFit(
              this.scaleValue,
              this.baseOffsetX + event.offsetX,
              this.baseOffsetY + event.offsetY,
              this.viewportWidth,
              this.viewportHeight,
              this.contentWidth,
              this.contentHeight
            );
            this.applyState(next);
          }),
        TapGesture({ count: 2 })
          .onAction(() => {
            if (!this.zoomEnabled) {
              return;
            }
            const toggled: ViewportTransformState = ShareViewportMath.toggleDoubleTap(this.scaleValue);
            this.applyState(toggled);
          })
      )
    )
  }
}
