// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { WhiteboardPoint, WhiteboardStroke, WhiteboardTool } from 'core_model';

export interface VectorStrokeRenderSpec {
  id: string;
  tool: WhiteboardTool;
  colorArgb: number;
  widthNormalized: number;
  points: Array<WhiteboardPoint>;
}

export function vectorStrokeFromWhiteboard(stroke: WhiteboardStroke): VectorStrokeRenderSpec {
  return {
    id: stroke.id,
    tool: stroke.tool,
    colorArgb: stroke.colorArgb,
    widthNormalized: stroke.widthNormalized,
    points: stroke.points
  };
}

export function argbIntToCssRgba(argb: number, alphaOverride: number = -1): string {
  const unsigned: number = argb >>> 0;
  const a: number = alphaOverride >= 0
    ? Math.min(1, Math.max(0, alphaOverride))
    : ((unsigned >>> 24) & 0xFF) / 255.0;
  const r: number = (unsigned >>> 16) & 0xFF;
  const g: number = (unsigned >>> 8) & 0xFF;
  const b: number = unsigned & 0xFF;
  return `rgba(${r}, ${g}, ${b}, ${a.toFixed(3)})`;
}

/**
 * Hardware-accelerated ArkUI Canvas2D vector stroke renderer shared by Whiteboard and Share Annotation.
 */
@Component
export struct VectorStrokeRenderer {
  @Prop @Watch('onRenderInputsChanged') strokes: Array<VectorStrokeRenderSpec> = [];
  @Prop @Watch('onRenderInputsChanged') activeStroke: VectorStrokeRenderSpec | null = null;
  @Prop @Watch('onRenderInputsChanged') backgroundCss: string = 'transparent';

  private settings: RenderingContextSettings = new RenderingContextSettings(true);
  private ctx: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.settings);
  private offscreenCanvas: OffscreenCanvas | null = null;
  private offscreenCtx: OffscreenCanvasRenderingContext2D | null = null;
  private cachedCommittedBitmap: ImageBitmap | null = null;
  private cachedStrokeCount: number = -1;
  private cachedLastStrokeId: string = '';
  private cachedBackgroundCss: string = '';
  private cachedWidth: number = 0;
  private cachedHeight: number = 0;
  private canvasWidth: number = 0;
  private canvasHeight: number = 0;
  private ready: boolean = false;

  aboutToDisappear(): void {
    this.releaseBitmapCache();
  }

  onRenderInputsChanged(): void {
    this.redraw();
  }

  private releaseBitmapCache(): void {
    if (this.cachedCommittedBitmap !== null) {
      try {
        this.cachedCommittedBitmap.close();
      } catch (_err) {
      }
      this.cachedCommittedBitmap = null;
    }
    this.offscreenCtx = null;
    this.offscreenCanvas = null;
    this.cachedStrokeCount = -1;
    this.cachedLastStrokeId = '';
    this.cachedBackgroundCss = '';
    this.cachedWidth = 0;
    this.cachedHeight = 0;
  }

  private ensureCommittedBitmap(w: number, h: number): void {
    const lastId: string = this.strokes.length > 0 ? this.strokes[this.strokes.length - 1].id : '';
    if (
      this.cachedCommittedBitmap !== null &&
      this.cachedStrokeCount === this.strokes.length &&
      this.cachedLastStrokeId === lastId &&
      this.cachedBackgroundCss === this.backgroundCss &&
      this.cachedWidth === w &&
      this.cachedHeight === h
    ) {
      return;
    }
    if (this.cachedCommittedBitmap !== null) {
      try {
        this.cachedCommittedBitmap.close();
      } catch (_err) {
      }
      this.cachedCommittedBitmap = null;
    }
    if (
      this.offscreenCanvas === null ||
      this.offscreenCtx === null ||
      this.cachedWidth !== w ||
      this.cachedHeight !== h
    ) {
      this.offscreenCanvas = new OffscreenCanvas(w, h);
      this.offscreenCtx = this.offscreenCanvas.getContext('2d', this.settings);
    }
    const offCtx: OffscreenCanvasRenderingContext2D = this.offscreenCtx;
    offCtx.clearRect(0, 0, w, h);
    if (this.backgroundCss !== 'transparent' && this.backgroundCss.length > 0) {
      offCtx.fillStyle = this.backgroundCss;
      offCtx.fillRect(0, 0, w, h);
    }
    for (let i: number = 0; i < this.strokes.length; i++) {
      this.drawSingleStroke(offCtx, this.strokes[i], w, h);
    }
    this.cachedCommittedBitmap = this.offscreenCanvas.transferToImageBitmap();
    this.cachedStrokeCount = this.strokes.length;
    this.cachedLastStrokeId = lastId;
    this.cachedBackgroundCss = this.backgroundCss;
    this.cachedWidth = w;
    this.cachedHeight = h;
  }

  private redraw(): void {
    if (!this.ready || this.canvasWidth <= 0 || this.canvasHeight <= 0) {
      return;
    }
    const w: number = this.canvasWidth;
    const h: number = this.canvasHeight;
    this.ensureCommittedBitmap(w, h);
    this.ctx.clearRect(0, 0, w, h);
    if (this.cachedCommittedBitmap !== null) {
      this.ctx.drawImage(this.cachedCommittedBitmap, 0, 0, w, h);
    }
    if (this.activeStroke !== null) {
      this.drawSingleStroke(this.ctx, this.activeStroke, w, h);
    }
  }

  private drawSingleStroke(
    targetCtx: CanvasRenderer,
    stroke: VectorStrokeRenderSpec,
    width: number,
    height: number
  ): void {
    const pts: Array<WhiteboardPoint> = stroke.points;
    if (pts.length === 0) {
      return;
    }
    const minDim: number = Math.min(width, height);
    const strokePx: number = Math.max(1.5, stroke.widthNormalized * minDim);
    targetCtx.save();
    targetCtx.lineCap = 'round';
    targetCtx.lineJoin = 'round';
    targetCtx.lineWidth = strokePx;

    if (stroke.tool === WhiteboardTool.ERASER) {
      targetCtx.globalCompositeOperation = 'destination-out';
      targetCtx.strokeStyle = 'rgba(0, 0, 0, 1.0)';
      targetCtx.fillStyle = 'rgba(0, 0, 0, 1.0)';
    } else if (stroke.tool === WhiteboardTool.HIGHLIGHTER) {
      targetCtx.strokeStyle = argbIntToCssRgba(stroke.colorArgb, 0.36);
      targetCtx.fillStyle = argbIntToCssRgba(stroke.colorArgb, 0.36);
      targetCtx.lineWidth = strokePx * 2.2;
    } else {
      targetCtx.strokeStyle = argbIntToCssRgba(stroke.colorArgb);
      targetCtx.fillStyle = argbIntToCssRgba(stroke.colorArgb);
    }

    if (stroke.tool === WhiteboardTool.LINE && pts.length >= 2) {
      const p0: WhiteboardPoint = pts[0];
      const p1: WhiteboardPoint = pts[pts.length - 1];
      targetCtx.beginPath();
      targetCtx.moveTo(p0.x * width, p0.y * height);
      targetCtx.lineTo(p1.x * width, p1.y * height);
      targetCtx.stroke();
      targetCtx.restore();
      return;
    }

    if (stroke.tool === WhiteboardTool.RECTANGLE && pts.length >= 2) {
      const p0: WhiteboardPoint = pts[0];
      const p1: WhiteboardPoint = pts[pts.length - 1];
      const rx: number = Math.min(p0.x, p1.x) * width;
      const ry: number = Math.min(p0.y, p1.y) * height;
      const rw: number = Math.abs(p1.x - p0.x) * width;
      const rh: number = Math.abs(p1.y - p0.y) * height;
      targetCtx.strokeRect(rx, ry, rw, rh);
      targetCtx.restore();
      return;
    }

    if (stroke.tool === WhiteboardTool.ELLIPSE && pts.length >= 2) {
      const p0: WhiteboardPoint = pts[0];
      const p1: WhiteboardPoint = pts[pts.length - 1];
      const cx: number = ((p0.x + p1.x) * 0.5) * width;
      const cy: number = ((p0.y + p1.y) * 0.5) * height;
      const radX: number = Math.max(1, Math.abs(p1.x - p0.x) * width * 0.5);
      const radY: number = Math.max(1, Math.abs(p1.y - p0.y) * height * 0.5);
      targetCtx.beginPath();
      targetCtx.ellipse(cx, cy, radX, radY, 0, 0, Math.PI * 2);
      targetCtx.stroke();
      targetCtx.restore();
      return;
    }

    if (pts.length === 1) {
      targetCtx.beginPath();
      targetCtx.arc(pts[0].x * width, pts[0].y * height, Math.max(1.5, strokePx * 0.5), 0, Math.PI * 2);
      targetCtx.fill();
      targetCtx.restore();
      return;
    }

    targetCtx.beginPath();
    targetCtx.moveTo(pts[0].x * width, pts[0].y * height);
    for (let j: number = 1; j < pts.length; j++) {
      targetCtx.lineTo(pts[j].x * width, pts[j].y * height);
    }
    targetCtx.stroke();

    if (stroke.tool === WhiteboardTool.LASER_POINTER) {
      const tip: WhiteboardPoint = pts[pts.length - 1];
      targetCtx.beginPath();
      targetCtx.fillStyle = argbIntToCssRgba(stroke.colorArgb, 0.95);
      targetCtx.arc(tip.x * width, tip.y * height, Math.max(4, strokePx * 1.4), 0, Math.PI * 2);
      targetCtx.fill();
    }
    targetCtx.restore();
  }

  build() {
    Canvas(this.ctx)
      .width('100%')
      .height('100%')
      .onReady(() => {
        this.ready = true;
        this.redraw();
      })
      .onSizeChange((_oldVal: SizeOptions, newVal: SizeOptions) => {
        const nextW: number = typeof newVal.width === 'number' ? newVal.width : Number(newVal.width);
        const nextH: number = typeof newVal.height === 'number' ? newVal.height : Number(newVal.height);
        if (!Number.isNaN(nextW) && !Number.isNaN(nextH) && (nextW !== this.canvasWidth || nextH !== this.canvasHeight)) {
          this.canvasWidth = nextW;
          this.canvasHeight = nextH;
          this.redraw();
        }
      })
  }
}
