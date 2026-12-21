// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppearanceMode, FloatingPosition, FloatingWindowPhysics } from 'core_model';
import {
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_EFFECT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  navGlassBg,
  paletteForMode
} from './CohavoraTheme';

@Builder
function emptyFloatingContent(): void {}

/**
 * Corner-snapping draggable floating PIP/self-view container with edge-magnetic collapse (35%)
 * and system avoid-area inset awareness.
 */
@Component
export struct DraggableFloatingContainer {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'nebula';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;
  @StorageLink(COHAVORA_BOTTOM_INSET_VP_KEY) bottomAvoidInsetVp: number = 0;

  @BuilderParam content: () => void = emptyFloatingContent;
  @Prop cardWidth: number = 112;
  @Prop cardHeight: number = 164;
  @Prop edgeMargin: number = 12;
  @Prop startRight: boolean = true;
  @Prop startBottom: boolean = false;

  @State posX: number = 12;
  @State posY: number = 12;
  @State dockedSide: string = 'none';
  private containerWidth: number = 0;
  private containerHeight: number = 0;
  private dragStartX: number = 12;
  private dragStartY: number = 12;
  private rawDragX: number = 12;
  private initializedPosition: boolean = false;

  build() {
    Stack({ alignContent: Alignment.TopStart }) {
      if (this.dockedSide !== 'none') {
        Column() {
          Text(this.dockedSide === 'left' ? '›' : '‹')
            .fontSize(20)
            .fontWeight(FontWeight.Bold)
            .fontColor(paletteForMode(this.themeMode).accent)
        }
        .width(28)
        .height(72)
        .justifyContent(FlexAlign.Center)
        .borderRadius(14)
        .backgroundColor(navGlassBg(paletteForMode(this.themeMode), this.effectMode, this.panelOpacityDelta))
        .border({ width: 1, color: paletteForMode(this.themeMode).glassBorder })
        .shadow({ radius: 12, color: '#33000000', offsetX: 0, offsetY: 4 })
        .position({
          x: this.dockedSide === 'left' ? 0 : Math.max(0, this.containerWidth - 28),
          y: Math.min(
            Math.max(this.edgeMargin + this.topAvoidInsetVp, this.posY),
            Math.max(this.edgeMargin + this.topAvoidInsetVp, this.containerHeight - 72 - this.edgeMargin - this.bottomAvoidInsetVp)
          )
        })
        .onClick(() => {
          const restored: FloatingPosition = FloatingWindowPhysics.clamp(
            this.dockedSide === 'left' ? this.edgeMargin : Math.max(this.edgeMargin, this.containerWidth - this.cardWidth - this.edgeMargin),
            this.posY,
            this.containerWidth,
            this.containerHeight,
            this.cardWidth,
            this.cardHeight,
            this.edgeMargin,
            this.topAvoidInsetVp,
            this.bottomAvoidInsetVp
          );
          this.getUIContext().animateTo({ duration: 220, curve: Curve.EaseOut }, () => {
            this.dockedSide = 'none';
            this.posX = restored.x;
            this.posY = restored.y;
          });
        })
      } else {
        Column() {
          this.content()
        }
        .width(this.cardWidth)
        .height(this.cardHeight)
        .position({ x: this.posX, y: this.posY })
        .gesture(
          PanGesture({ fingers: 1 })
            .onActionStart(() => {
              this.dragStartX = this.posX;
              this.dragStartY = this.posY;
              this.rawDragX = this.posX;
            })
            .onActionUpdate((event: GestureEvent) => {
              if (this.containerWidth <= 0 || this.containerHeight <= 0) {
                return;
              }
              this.rawDragX = this.dragStartX + event.offsetX;
              const clamped: FloatingPosition = FloatingWindowPhysics.clamp(
                this.rawDragX,
                this.dragStartY + event.offsetY,
                this.containerWidth,
                this.containerHeight,
                this.cardWidth,
                this.cardHeight,
                this.edgeMargin,
                this.topAvoidInsetVp,
                this.bottomAvoidInsetVp
              );
              const overflowMinX: number = -this.cardWidth * 0.45;
              const overflowMaxX: number = this.containerWidth - this.cardWidth * 0.55;
              this.posX = Math.min(Math.max(this.rawDragX, overflowMinX), overflowMaxX);
              this.posY = clamped.y;
            })
            .onActionEnd(() => {
              if (this.containerWidth <= 0 || this.containerHeight <= 0) {
                return;
              }
              const nextDock: string = FloatingWindowPhysics.resolveMagneticDock(
                this.rawDragX,
                this.containerWidth,
                this.cardWidth
              );
              if (nextDock !== 'none') {
                this.getUIContext().animateTo({ duration: 200, curve: Curve.EaseOut }, () => {
                  this.dockedSide = nextDock;
                });
                return;
              }
              const snapped: FloatingPosition = FloatingWindowPhysics.snapToNearestCorner(
                this.posX,
                this.posY,
                this.containerWidth,
                this.containerHeight,
                this.cardWidth,
                this.cardHeight,
                this.edgeMargin,
                this.topAvoidInsetVp,
                this.bottomAvoidInsetVp
              );
              this.getUIContext().animateTo({ duration: 220, curve: Curve.EaseOut }, () => {
                this.posX = snapped.x;
                this.posY = snapped.y;
              });
            })
        )
      }
    }
    .width('100%')
    .height('100%')
    .hitTestBehavior(HitTestMode.Transparent)
    .onSizeChange((_oldSize: SizeOptions, newSize: SizeOptions) => {
      const nextW: number = typeof newSize.width === 'number' ? newSize.width : Number(newSize.width);
      const nextH: number = typeof newSize.height === 'number' ? newSize.height : Number(newSize.height);
      if (Number.isNaN(nextW) || Number.isNaN(nextH)) {
        return;
      }
      this.containerWidth = nextW;
      this.containerHeight = nextH;
      if (this.containerWidth > 0 && this.containerHeight > 0) {
        if (!this.initializedPosition) {
          this.initializedPosition = true;
          this.posX = this.startRight
            ? Math.max(this.edgeMargin, this.containerWidth - this.cardWidth - this.edgeMargin)
            : this.edgeMargin;
          const minY: number = this.edgeMargin + this.topAvoidInsetVp;
          this.posY = this.startBottom
            ? Math.max(minY, this.containerHeight - this.cardHeight - this.edgeMargin - this.bottomAvoidInsetVp)
            : minY;
        } else {
          const clamped: FloatingPosition = FloatingWindowPhysics.clamp(
            this.posX,
            this.posY,
            this.containerWidth,
            this.containerHeight,
            this.cardWidth,
            this.cardHeight,
            this.edgeMargin,
            this.topAvoidInsetVp,
            this.bottomAvoidInsetVp
          );
          this.posX = clamped.x;
          this.posY = clamped.y;
        }
      }
    })
  }
}
