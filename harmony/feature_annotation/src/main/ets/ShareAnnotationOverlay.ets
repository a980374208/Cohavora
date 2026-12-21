// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  AnnotationPoint,
  AnnotationStroke,
  AnnotationTool,
  AppearanceMode,
  ShareFitRect,
  ShareViewportMath,
  ViewportTransformState
} from 'core_model';
import {
  COHAVORA_THEME_MODE_KEY,
  CohavoraTestTags,
  argbIntToCssRgba,
  paletteForMode
} from 'core_designsystem';
import {
  AnnotationSyncBus,
  AnnotationSyncListener
} from 'core_media';
import { AnnotationStrings } from './AnnotationStrings';

import {
  ANN_STORAGE_ACTION_CMD,
  ANN_STORAGE_ACTION_SEQ
} from './AnnotationSubWindowController';

export const TOPIC_ANNOTATION_META: string = 'cohavora.annotation.meta';

export enum AnnotationUiTool {
  PEN = 'pen',
  HIGHLIGHT = 'highlight',
  LINE = 'line',
  RECTANGLE = 'rectangle',
  ELLIPSE = 'ellipse',
  ARROW = 'arrow',
  TEXT = 'text',
  ERASER = 'eraser',
  LASER = 'laser'
}

export interface AnnotationOverlayItem {
  id: string;
  authorId: string;
  tool: AnnotationUiTool;
  colorArgb: number;
  widthNormalized: number;
  points: Array<AnnotationPoint>;
  text: string;
  targetStreamId: string;
}

export function copyAnnotationPoints(points: Array<AnnotationPoint>): Array<AnnotationPoint> {
  const out: Array<AnnotationPoint> = [];
  for (let i = 0; i < points.length; i++) {
    out.push({ x: points[i].x, y: points[i].y });
  }
  return out;
}

export function mapCoreAnnotationTool(tool: AnnotationTool): AnnotationUiTool {
  switch (tool) {
    case AnnotationTool.ARROW:
      return AnnotationUiTool.ARROW;
    case AnnotationTool.HIGHLIGHT:
      return AnnotationUiTool.HIGHLIGHT;
    case AnnotationTool.LASER:
      return AnnotationUiTool.LASER;
    case AnnotationTool.ERASER:
      return AnnotationUiTool.ERASER;
    default:
      return AnnotationUiTool.PEN;
  }
}

export function mapUiAnnotationTool(tool: AnnotationUiTool): AnnotationTool | null {
  switch (tool) {
    case AnnotationUiTool.PEN:
      return AnnotationTool.PEN;
    case AnnotationUiTool.ARROW:
      return AnnotationTool.ARROW;
    case AnnotationUiTool.HIGHLIGHT:
      return AnnotationTool.HIGHLIGHT;
    case AnnotationUiTool.LASER:
      return AnnotationTool.LASER;
    case AnnotationUiTool.ERASER:
      return AnnotationTool.ERASER;
    default:
      return null;
  }
}

function mapNormalizedToCanvasPoint(
  nx: number,
  ny: number,
  w: number,
  h: number,
  contentWidth: number,
  contentHeight: number,
  transform: ViewportTransformState
): AnnotationPoint {
  const fit: ShareFitRect = ShareViewportMath.computeFitRect(w, h, contentWidth, contentHeight);
  const baseX: number = fit.left + nx * fit.width;
  const baseY: number = fit.top + ny * fit.height;
  const scale: number = transform.scale > 0 ? transform.scale : 1.0;
  const cx: number = w * 0.5;
  const cy: number = h * 0.5;
  return {
    x: cx + (baseX - cx) * scale + transform.offsetX,
    y: cy + (baseY - cy) * scale + transform.offsetY
  };
}

function distancePointToSegmentNorm(
  px: number,
  py: number,
  ax: number,
  ay: number,
  bx: number,
  by: number
): number {
  const dx: number = bx - ax;
  const dy: number = by - ay;
  const lenSq: number = dx * dx + dy * dy;
  if (lenSq <= 1e-8) {
    return Math.hypot(px - ax, py - ay);
  }
  const t: number = Math.min(1, Math.max(0, ((px - ax) * dx + (py - ay) * dy) / lenSq));
  return Math.hypot(px - (ax + t * dx), py - (ay + t * dy));
}

function hitTestAnnotationItemNorm(item: AnnotationOverlayItem, nx: number, ny: number, threshold: number): boolean {
  if (item.points.length === 0) {
    return false;
  }
  if (item.points.length === 1 || item.tool === AnnotationUiTool.TEXT) {
    return Math.hypot(item.points[0].x - nx, item.points[0].y - ny) <= threshold * 1.4;
  }
  const first: AnnotationPoint = item.points[0];
  const last: AnnotationPoint = item.points[item.points.length - 1];
  if (item.tool === AnnotationUiTool.RECTANGLE || item.tool === AnnotationUiTool.ELLIPSE) {
    const minX: number = Math.min(first.x, last.x);
    const maxX: number = Math.max(first.x, last.x);
    const minY: number = Math.min(first.y, last.y);
    const maxY: number = Math.max(first.y, last.y);
    if (nx < minX - threshold || nx > maxX + threshold || ny < minY - threshold || ny > maxY + threshold) {
      return false;
    }
    const nearLeft: boolean = Math.abs(nx - minX) <= threshold;
    const nearRight: boolean = Math.abs(nx - maxX) <= threshold;
    const nearTop: boolean = Math.abs(ny - minY) <= threshold;
    const nearBottom: boolean = Math.abs(ny - maxY) <= threshold;
    return nearLeft || nearRight || nearTop || nearBottom;
  }
  if (item.tool === AnnotationUiTool.LINE || item.tool === AnnotationUiTool.ARROW) {
    return distancePointToSegmentNorm(nx, ny, first.x, first.y, last.x, last.y) <= threshold;
  }
  for (let p: number = 0; p < item.points.length - 1; p++) {
    if (distancePointToSegmentNorm(nx, ny, item.points[p].x, item.points[p].y, item.points[p + 1].x, item.points[p + 1].y) <= threshold) {
      return true;
    }
  }
  return false;
}

export function drawAnnotationItem(
  ctx: CanvasRenderer,
  item: AnnotationOverlayItem,
  w: number,
  h: number,
  contentWidth: number = 0,
  contentHeight: number = 0,
  transform: ViewportTransformState = { scale: 1.0, offsetX: 0, offsetY: 0 }
): void {
  if (item.points.length === 0) {
    return;
  }
  const fit: ShareFitRect = ShareViewportMath.computeFitRect(w, h, contentWidth, contentHeight);
  const effScale: number = transform.scale > 0 ? transform.scale : 1.0;
  const strokePx: number = Math.max(2, item.widthNormalized * Math.min(fit.width, fit.height) * effScale);
  ctx.save();
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';
  ctx.globalAlpha = 1.0;

  if (item.tool === AnnotationUiTool.TEXT) {
    const pt = mapNormalizedToCanvasPoint(item.points[0].x, item.points[0].y, w, h, contentWidth, contentHeight, transform);
    const fontSize: number = Math.max(15, Math.round(strokePx * 4.0));
    ctx.font = `700 ${fontSize}px sans-serif`;
    ctx.fillStyle = argbIntToCssRgba(item.colorArgb);
    ctx.fillText(item.text, pt.x, pt.y);
    ctx.restore();
    return;
  }

  if (item.tool === AnnotationUiTool.HIGHLIGHT) {
    ctx.strokeStyle = argbIntToCssRgba(item.colorArgb, 0.36);
    ctx.lineWidth = strokePx * 2.8;
  } else if (item.tool === AnnotationUiTool.LASER) {
    ctx.strokeStyle = 'rgba(239, 68, 68, 0.88)';
    ctx.lineWidth = strokePx * 1.4;
  } else {
    ctx.strokeStyle = argbIntToCssRgba(item.colorArgb);
    ctx.lineWidth = strokePx;
  }

  const firstRaw: AnnotationPoint = item.points[0];
  const lastRaw: AnnotationPoint = item.points[item.points.length - 1];
  const first: AnnotationPoint = mapNormalizedToCanvasPoint(firstRaw.x, firstRaw.y, w, h, contentWidth, contentHeight, transform);
  const last: AnnotationPoint = mapNormalizedToCanvasPoint(lastRaw.x, lastRaw.y, w, h, contentWidth, contentHeight, transform);

  if (item.tool === AnnotationUiTool.RECTANGLE) {
    ctx.strokeRect(
      Math.min(first.x, last.x),
      Math.min(first.y, last.y),
      Math.abs(last.x - first.x),
      Math.abs(last.y - first.y)
    );
  } else if (item.tool === AnnotationUiTool.ELLIPSE) {
    ctx.beginPath();
    ctx.ellipse(
      (first.x + last.x) * 0.5,
      (first.y + last.y) * 0.5,
      Math.max(1, Math.abs(last.x - first.x) * 0.5),
      Math.max(1, Math.abs(last.y - first.y) * 0.5),
      0,
      0,
      Math.PI * 2
    );
    ctx.stroke();
  } else if (item.tool === AnnotationUiTool.LINE) {
    ctx.beginPath();
    ctx.moveTo(first.x, first.y);
    ctx.lineTo(last.x, last.y);
    ctx.stroke();
  } else if (item.tool === AnnotationUiTool.ARROW) {
    const x1: number = first.x;
    const y1: number = first.y;
    const x2: number = last.x;
    const y2: number = last.y;
    ctx.beginPath();
    ctx.moveTo(x1, y1);
    ctx.lineTo(x2, y2);
    ctx.stroke();
    const angle: number = Math.atan2(y2 - y1, x2 - x1);
    const headLen: number = Math.max(12, strokePx * 3.0);
    ctx.beginPath();
    ctx.moveTo(x2, y2);
    ctx.lineTo(x2 - headLen * Math.cos(angle - Math.PI / 6), y2 - headLen * Math.sin(angle - Math.PI / 6));
    ctx.moveTo(x2, y2);
    ctx.lineTo(x2 - headLen * Math.cos(angle + Math.PI / 6), y2 - headLen * Math.sin(angle + Math.PI / 6));
    ctx.stroke();
  } else {
    ctx.beginPath();
    ctx.moveTo(first.x, first.y);
    for (let i = 1; i < item.points.length; i++) {
      const pt: AnnotationPoint = mapNormalizedToCanvasPoint(
        item.points[i].x,
        item.points[i].y,
        w,
        h,
        contentWidth,
        contentHeight,
        transform
      );
      ctx.lineTo(pt.x, pt.y);
    }
    ctx.stroke();
  }
  ctx.restore();
}

/**
 * Shared 9-tool annotation canvas & compact toolbar engine used by both
 * ShareAnnotationOverlay (inline on shared stage) and AnnotationScreen (SubWindow / full-screen).
 */
@Component
export struct ShareAnnotationCanvasStage {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Prop roomHandle: number = 0;
  @Prop localIdentity: string = 'local';
  @Prop @Watch('onTargetStreamChanged') targetStreamId: string = 'screen_share';
  @Prop @Watch('onDrawModePropChanged') drawMode: boolean = true;
  @Prop showGlowingToggleBall: boolean = false;
  @Prop hideBottomToolbar: boolean = false;
  @Prop readOnly: boolean = false;
  @Prop modeStatusLabel: string = '';
  @Prop @Watch('onViewportChanged') contentWidth: number = 0;
  @Prop @Watch('onViewportChanged') contentHeight: number = 0;
  @Prop @Watch('onViewportChanged') viewportScale: number = 1.0;
  @Prop @Watch('onViewportChanged') viewportOffsetX: number = 0;
  @Prop @Watch('onViewportChanged') viewportOffsetY: number = 0;
  @StorageProp(ANN_STORAGE_ACTION_SEQ) @Watch('onExternalActionChanged') externalActionSeq: number = 0;

  annotationBus: AnnotationSyncBus | null = null;
  onToggleDrawMode: (nextDrawMode: boolean) => void = (_m: boolean) => {};
  onExit: () => void = () => {};

  @State selectedTool: AnnotationUiTool = AnnotationUiTool.PEN;
  @State selectedColorArgb: number = 0xFFEF4444;
  @State selectedWidthNorm: number = 0.0055;
  @State showTextDialog: boolean = false;
  @State pendingTextPoint: AnnotationPoint = { x: 0.5, y: 0.5 };
  @State pendingText: string = '';
  @State canvasWidth: number = 1;
  @State canvasHeight: number = 1;

  private laserPoint: AnnotationPoint | null = null;
  private items: Array<AnnotationOverlayItem> = [];
  private activeDraft: AnnotationOverlayItem | null = null;
  private busListener: AnnotationSyncListener | null = null;
  private canvasSettings: RenderingContextSettings = new RenderingContextSettings(true);
  private ctx: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.canvasSettings);
  private committedCanvas: OffscreenCanvas | null = null;
  private committedCtx: OffscreenCanvasRenderingContext2D | null = null;
  private committedBitmap: ImageBitmap | null = null;
  private committedDirty: boolean = true;
  private committedW: number = 0;
  private committedH: number = 0;
  private lastLaserSentAtMs: number = 0;

  onDrawModePropChanged(): void {
    if (!this.drawMode) {
      this.activeDraft = null;
      this.stopLocalLaser();
    }
    this.redraw();
  }

  onViewportChanged(): void {
    this.committedDirty = true;
    this.redraw();
  }

  private currentTransform(): ViewportTransformState {
    return {
      scale: this.viewportScale > 0 ? this.viewportScale : 1.0,
      offsetX: this.viewportOffsetX,
      offsetY: this.viewportOffsetY
    };
  }

  onTargetStreamChanged(): void {
    this.activeDraft = null;
    this.laserPoint = null;
    this.showTextDialog = false;
    this.lastLaserSentAtMs = 0;
    this.syncFromBus(this.annotationBus?.getStrokes() ?? []);
  }

  onExternalActionChanged(): void {
    if (this.readOnly) {
      return;
    }
    const cmd: string = AppStorage.get<string>(ANN_STORAGE_ACTION_CMD) ?? '';
    if (cmd === 'undo') {
      this.performUndo();
    } else if (cmd === 'clear') {
      this.performClear();
    } else if (cmd.startsWith('tool:')) {
      const toolKey: string = cmd.substring(5);
      if (toolKey === 'pen') {
        this.selectedTool = AnnotationUiTool.PEN;
      } else if (toolKey === 'highlight') {
        this.selectedTool = AnnotationUiTool.HIGHLIGHT;
      } else if (toolKey === 'eraser') {
        this.selectedTool = AnnotationUiTool.ERASER;
      } else if (toolKey === 'laser') {
        this.selectedTool = AnnotationUiTool.LASER;
      }
    } else if (cmd.startsWith('color:')) {
      const parsed: number = Number(cmd.substring(6));
      if (!Number.isNaN(parsed) && parsed !== 0) {
        this.selectedColorArgb = parsed;
      }
    }
  }

  aboutToAppear(): void {
    if (this.annotationBus !== null) {
      this.syncFromBus(this.annotationBus.getStrokes());
      const listener: AnnotationSyncListener = (strokes: Array<AnnotationStroke>) => {
        this.syncFromBus(strokes);
      };
      this.busListener = listener;
      this.annotationBus.addListener(listener);
    }
  }

  aboutToDisappear(): void {
    this.stopLocalLaser();
    this.releaseCommittedLayer();
    if (this.annotationBus !== null && this.busListener !== null) {
      this.annotationBus.removeListener(this.busListener);
    }
    this.busListener = null;
  }

  private releaseCommittedLayer(): void {
    if (this.committedBitmap !== null) {
      try {
        this.committedBitmap.close();
      } catch (_err) {
      }
      this.committedBitmap = null;
    }
    this.committedCtx = null;
    this.committedCanvas = null;
    this.committedW = 0;
    this.committedH = 0;
    this.committedDirty = true;
  }

  private syncFromBus(busStrokes: Array<AnnotationStroke>): void {
    const next: Array<AnnotationOverlayItem> = [];
    for (let i = 0; i < busStrokes.length; i++) {
      const st = busStrokes[i];
      if (st.targetStreamId !== this.targetStreamId) {
        continue;
      }
      let tool: AnnotationUiTool = mapCoreAnnotationTool(st.tool);
      switch (st.shapeTool) {
        case AnnotationUiTool.LINE:
          tool = AnnotationUiTool.LINE;
          break;
        case AnnotationUiTool.RECTANGLE:
          tool = AnnotationUiTool.RECTANGLE;
          break;
        case AnnotationUiTool.ELLIPSE:
          tool = AnnotationUiTool.ELLIPSE;
          break;
        case AnnotationUiTool.TEXT:
          tool = AnnotationUiTool.TEXT;
          break;
      }
      next.push({
        id: st.strokeId,
        authorId: st.authorId,
        tool: tool,
        colorArgb: st.colorArgb,
        widthNormalized: st.widthNormalized,
        points: copyAnnotationPoints(st.points),
        text: st.text ?? '',
        targetStreamId: st.targetStreamId
      });
    }
    this.items = next;
    this.committedDirty = true;
    this.redraw();
  }

  private eraseNear(nx: number, ny: number): void {
    const threshold: number = 0.055;
    const onlineRoom: boolean = this.annotationBus !== null && this.roomHandle > 0;
    let erasedCount: number = 0;
    let lastLocalIdx: number = -1;
    let erasedOnlyLastLocal: boolean = true;
    for (let i: number = 0; i < this.items.length; i++) {
      if (!onlineRoom || this.items[i].authorId === this.localIdentity) {
        lastLocalIdx = i;
      }
    }
    const kept: Array<AnnotationOverlayItem> = [];
    const keptLocal: Array<AnnotationOverlayItem> = [];
    for (let i: number = 0; i < this.items.length; i++) {
      const item = this.items[i];
      const canErase: boolean = !onlineRoom || item.authorId === this.localIdentity;
      const hit: boolean = canErase && hitTestAnnotationItemNorm(item, nx, ny, threshold);
      if (hit) {
        erasedCount += 1;
        if (i !== lastLocalIdx) {
          erasedOnlyLastLocal = false;
        }
      } else {
        kept.push(item);
        if (item.authorId === this.localIdentity) {
          keptLocal.push(item);
        }
      }
    }
    if (erasedCount === 0) {
      return;
    }
    if (onlineRoom && this.annotationBus !== null) {
      if (erasedCount === 1 && erasedOnlyLastLocal) {
        try {
          this.annotationBus.undoByAuthor(this.roomHandle, this.localIdentity, this.targetStreamId);
        } catch (_err) {
        }
      } else {
        try {
          this.annotationBus.clearOwnStrokes(this.roomHandle, this.localIdentity, this.targetStreamId);
          for (let i: number = 0; i < keptLocal.length; i++) {
            const k: AnnotationOverlayItem = keptLocal[i];
            const mappedTool: AnnotationTool | null = mapUiAnnotationTool(k.tool);
            const coreTool: AnnotationTool = mappedTool !== null ? mappedTool : AnnotationTool.PEN;
            const wireStroke: AnnotationStroke = {
              strokeId: k.id,
              authorId: k.authorId,
              tool: coreTool,
              colorArgb: k.colorArgb,
              widthNormalized: k.widthNormalized,
              points: copyAnnotationPoints(k.points),
              targetStreamId: k.targetStreamId
            };
            this.annotationBus.publishStroke(this.roomHandle, wireStroke, k.tool, k.text, true);
          }
        } catch (_err) {
        }
      }
      return;
    }
    this.items = kept;
    this.committedDirty = true;
    this.redraw();
  }

  private commitItem(item: AnnotationOverlayItem): void {
    this.items.push(item);
    this.committedDirty = true;
    const mappedTool: AnnotationTool | null = mapUiAnnotationTool(item.tool);
    const coreTool: AnnotationTool = mappedTool !== null ? mappedTool : AnnotationTool.PEN;
    if (this.annotationBus !== null && this.roomHandle > 0) {
      const wireStroke: AnnotationStroke = {
        strokeId: item.id,
        authorId: item.authorId,
        tool: coreTool,
        colorArgb: item.colorArgb,
        widthNormalized: item.widthNormalized,
        points: copyAnnotationPoints(item.points),
        targetStreamId: item.targetStreamId
      };
      try {
        this.annotationBus.publishStroke(this.roomHandle, wireStroke, item.tool, item.text, true);
      } catch (_err) {
      }
    }
    this.redraw();
  }

  private performUndo(): void {
    if (this.annotationBus !== null && this.roomHandle > 0) {
      try {
        this.annotationBus.undoByAuthor(this.roomHandle, this.localIdentity, this.targetStreamId);
      } catch (_err) {
      }
      return;
    }
    this.items.pop();
    this.committedDirty = true;
    this.redraw();
  }

  private performClear(): void {
    this.activeDraft = null;
    this.stopLocalLaser();
    this.committedDirty = true;
    if (this.annotationBus !== null && this.roomHandle > 0) {
      try {
        this.annotationBus.clearOwnStrokes(this.roomHandle, this.localIdentity, this.targetStreamId);
      } catch (_err) {
      }
    } else {
      this.items = [];
    }
    this.redraw();
  }

  private toNorm(touch: TouchObject): AnnotationPoint {
    const w: number = Math.max(1, this.canvasWidth);
    const h: number = Math.max(1, this.canvasHeight);
    const norm: Array<number> = ShareViewportMath.inverseTransformNormalized(
      touch.x,
      touch.y,
      w,
      h,
      this.contentWidth,
      this.contentHeight,
      this.currentTransform()
    );
    return {
      x: norm[0],
      y: norm[1]
    };
  }

  private handleCanvasTouch(event: TouchEvent): void {
    if (this.readOnly || !this.drawMode) {
      return;
    }
    if ((event.type === TouchType.Up || event.type === TouchType.Cancel) && this.laserPoint !== null) {
      this.stopLocalLaser();
      this.redraw();
      return;
    }
    if (event.type === TouchType.Cancel) {
      this.activeDraft = null;
      this.redraw();
      return;
    }
    if (event.type === TouchType.Down && event.touches.length > 0) {
      const pt: AnnotationPoint = this.toNorm(event.touches[0]);
      if (this.selectedTool === AnnotationUiTool.TEXT) {
        this.pendingTextPoint = pt;
        this.pendingText = '';
        this.showTextDialog = true;
        return;
      }
      if (this.selectedTool === AnnotationUiTool.ERASER) {
        this.eraseNear(pt.x, pt.y);
        return;
      }
      if (this.selectedTool === AnnotationUiTool.LASER) {
        this.laserPoint = pt;
        const nowMs: number = Date.now();
        if (this.annotationBus !== null && this.roomHandle > 0 && nowMs - this.lastLaserSentAtMs >= 50) {
          this.lastLaserSentAtMs = nowMs;
          try {
            this.annotationBus.publishLaser(this.roomHandle, this.localIdentity, pt, this.targetStreamId, true);
          } catch (_err) {}
        }
        this.redraw();
        return;
      }
      this.activeDraft = {
        id: `ann_${Date.now()}_${Math.floor(Math.random() * 10000)}`,
        authorId: this.localIdentity,
        tool: this.selectedTool,
        colorArgb: this.selectedColorArgb,
        widthNormalized: this.selectedWidthNorm,
        points: [pt],
        text: '',
        targetStreamId: this.targetStreamId
      };
      this.redraw();
    } else if (event.type === TouchType.Move && event.touches.length > 0) {
      const pt: AnnotationPoint = this.toNorm(event.touches[0]);
      if (this.selectedTool === AnnotationUiTool.ERASER) {
        this.eraseNear(pt.x, pt.y);
        return;
      }
      if (this.selectedTool === AnnotationUiTool.LASER) {
        this.laserPoint = pt;
        const nowMs: number = Date.now();
        if (this.annotationBus !== null && this.roomHandle > 0 && nowMs - this.lastLaserSentAtMs >= 50) {
          this.lastLaserSentAtMs = nowMs;
          try {
            this.annotationBus.publishLaser(this.roomHandle, this.localIdentity, pt, this.targetStreamId, true);
          } catch (_err) {}
        }
        this.redraw();
        return;
      }
      if (this.activeDraft !== null) {
        const freehand: boolean =
          this.activeDraft.tool === AnnotationUiTool.PEN ||
          this.activeDraft.tool === AnnotationUiTool.HIGHLIGHT;
        if (freehand) {
          if (this.activeDraft.points.length > 0) {
            const lastPt: AnnotationPoint = this.activeDraft.points[this.activeDraft.points.length - 1];
            const distPx: number = Math.hypot(
              (pt.x - lastPt.x) * Math.max(1, this.canvasWidth),
              (pt.y - lastPt.y) * Math.max(1, this.canvasHeight)
            );
            if (distPx < 1.5) {
              return;
            }
          }
          this.activeDraft.points.push(pt);
        } else {
          if (this.activeDraft.points.length === 1) {
            this.activeDraft.points.push(pt);
          } else {
            this.activeDraft.points[this.activeDraft.points.length - 1] = pt;
          }
        }
        this.redraw();
      }
    } else if (event.type === TouchType.Up) {
      if (this.activeDraft !== null) {
        const done: AnnotationOverlayItem = {
          id: this.activeDraft.id,
          authorId: this.activeDraft.authorId,
          tool: this.activeDraft.tool,
          colorArgb: this.activeDraft.colorArgb,
          widthNormalized: this.activeDraft.widthNormalized,
          points: copyAnnotationPoints(this.activeDraft.points),
          text: this.activeDraft.text,
          targetStreamId: this.activeDraft.targetStreamId
        };
        this.activeDraft = null;
        if (done.points.length === 1) {
          done.points.push({
            x: Math.min(1, done.points[0].x + 0.002),
            y: Math.min(1, done.points[0].y + 0.002)
          });
        }
        this.commitItem(done);
      }
    }
  }

  private rebuildCommittedLayer(w: number, h: number): void {
    if (w <= 1 || h <= 1) {
      return;
    }
    if (
      this.committedCanvas === null ||
      this.committedCtx === null ||
      this.committedW !== w ||
      this.committedH !== h
    ) {
      this.committedCanvas = new OffscreenCanvas(w, h);
      this.committedCtx = this.committedCanvas.getContext('2d', this.canvasSettings);
      this.committedW = w;
      this.committedH = h;
    }
    const offCtx: OffscreenCanvasRenderingContext2D = this.committedCtx;
    offCtx.clearRect(0, 0, w, h);
    const tf: ViewportTransformState = this.currentTransform();
    for (let i = 0; i < this.items.length; i++) {
      drawAnnotationItem(offCtx, this.items[i], w, h, this.contentWidth, this.contentHeight, tf);
    }
    const nextBitmap: ImageBitmap = this.committedCanvas.transferToImageBitmap();
    if (this.committedBitmap !== null) {
      try {
        this.committedBitmap.close();
      } catch (_err) {
      }
    }
    this.committedBitmap = nextBitmap;
    this.committedDirty = false;
  }

  private stopLocalLaser(): void {
    if (this.laserPoint === null) {
      return;
    }
    this.laserPoint = null;
    this.lastLaserSentAtMs = 0;
    try {
      this.annotationBus?.publishLaser(this.roomHandle, this.localIdentity, null, this.targetStreamId);
    } catch (_err) {
    }
  }

  private redraw(): void {
    const w: number = this.canvasWidth;
    const h: number = this.canvasHeight;
    if (w <= 1 || h <= 1) {
      return;
    }
    if (this.items.length === 0) {
      if (this.committedBitmap !== null) {
        this.releaseCommittedLayer();
      }
    } else if (
      this.committedDirty ||
      this.committedBitmap === null ||
      this.committedW !== w ||
      this.committedH !== h
    ) {
      this.rebuildCommittedLayer(w, h);
    }
    this.ctx.clearRect(0, 0, w, h);
    if (this.committedBitmap !== null) {
      this.ctx.drawImage(this.committedBitmap, 0, 0, w, h);
    }
    const tf: ViewportTransformState = this.currentTransform();
    if (this.activeDraft !== null) {
      drawAnnotationItem(this.ctx, this.activeDraft, w, h, this.contentWidth, this.contentHeight, tf);
    }
    const laserPoint: AnnotationPoint | null =
      this.laserPoint ?? this.annotationBus?.getLaserPoint(this.targetStreamId) ?? null;
    if (laserPoint !== null) {
      const mappedLaser: AnnotationPoint = mapNormalizedToCanvasPoint(
        laserPoint.x,
        laserPoint.y,
        w,
        h,
        this.contentWidth,
        this.contentHeight,
        tf
      );
      const lx: number = mappedLaser.x;
      const ly: number = mappedLaser.y;
      this.ctx.save();
      this.ctx.fillStyle = 'rgba(239, 68, 68, 0.30)';
      this.ctx.beginPath();
      this.ctx.arc(lx, ly, 16, 0, Math.PI * 2);
      this.ctx.fill();
      this.ctx.fillStyle = '#FFEF4444';
      this.ctx.beginPath();
      this.ctx.arc(lx, ly, 6, 0, Math.PI * 2);
      this.ctx.fill();
      this.ctx.restore();
    }
  }

  @Builder
  private renderToolBtn(tool: AnnotationUiTool, label: string) {
    Button(label)
      .height(30)
      .fontSize(11)
      .fontWeight(this.selectedTool === tool ? FontWeight.Bold : FontWeight.Normal)
      .fontColor(this.selectedTool === tool ? '#FF0B111A' : '#FFF1F5F9')
      .backgroundColor(this.selectedTool === tool ? '#FF2DD4BF' : '#26FFFFFF')
      .borderRadius(12)
      .padding({ left: 9, right: 9 })
      .onClick(() => {
        this.selectedTool = tool;
        if (!this.drawMode) {
          this.onToggleDrawMode(true);
        }
      })
  }

  @Builder
  private renderColorDot(colorArgb: number, hexCss: string) {
    Stack() {
      Circle()
        .width(18)
        .height(18)
        .fill(hexCss)
        .border({
          width: (this.selectedColorArgb >>> 0) === (colorArgb >>> 0) ? 2 : 1,
          color: (this.selectedColorArgb >>> 0) === (colorArgb >>> 0) ? '#FFFFFFFF' : '#44FFFFFF'
        })
    }
    .width(24)
    .height(24)
    .onClick(() => {
      this.selectedColorArgb = colorArgb;
    })
  }

  @Builder
  private renderWidthDot(widthNorm: number, pxSize: number) {
    Stack() {
      Circle()
        .width(pxSize)
        .height(pxSize)
        .fill(
          Math.abs(this.selectedWidthNorm - widthNorm) < 0.0005
            ? '#FF2DD4BF'
            : '#FFCBD5E1'
        )
    }
    .width(24)
    .height(24)
    .borderRadius(12)
    .backgroundColor(
      Math.abs(this.selectedWidthNorm - widthNorm) < 0.0005
        ? '#332DD4BF'
        : '#18FFFFFF'
    )
    .onClick(() => {
      this.selectedWidthNorm = widthNorm;
    })
  }

  build() {
    Stack({ alignContent: Alignment.Bottom }) {
      // Transparent vector annotation canvas; HitTestMode.None in pass-through lets underlying share gestures work
      Canvas(this.ctx)
        .width('100%')
        .height('100%')
        .hitTestBehavior(this.drawMode ? HitTestMode.Default : HitTestMode.None)
        .onReady(() => {
          this.redraw();
        })
        .onSizeChange((_oldSize: SizeOptions, newSize: SizeOptions) => {
          const w: number = Number(newSize.width);
          const h: number = Number(newSize.height);
          if (w > 1 && h > 1 && (w !== this.canvasWidth || h !== this.canvasHeight)) {
            this.canvasWidth = w;
            this.canvasHeight = h;
            this.committedDirty = true;
            this.redraw();
          }
        })
        .onTouch((event: TouchEvent) => {
          this.handleCanvasTouch(event);
        })

      // Glowing floating mode ball (optional header corner) + status hint
      if (this.showGlowingToggleBall) {
        Row({ space: 8 }) {
          Text(
            this.modeStatusLabel.length > 0
              ? this.modeStatusLabel
              : (this.drawMode ? AnnotationStrings.drawModeHint() : AnnotationStrings.passThroughHint())
          )
            .fontSize(11)
            .fontColor('#FFE2E8F0')
            .padding({ left: 10, right: 10, top: 6, bottom: 6 })
            .borderRadius(999)
            .backgroundColor('#CC0F172A')
            .border({ width: 1, color: '#33FFFFFF' })

          Button(this.drawMode ? AnnotationStrings.drawModeLabel() : AnnotationStrings.passThroughLabel())
            .height(36)
            .fontSize(11)
            .fontWeight(FontWeight.Bold)
            .fontColor('#FF0B111A')
            .backgroundColor(this.drawMode ? '#FF2DD4BF' : '#FFF59E0B')
            .borderRadius(18)
            .shadow({
              radius: 16,
              color: this.drawMode ? '#882DD4BF' : '#88F59E0B',
              offsetX: 0,
              offsetY: 0
            })
            .onClick(() => {
              this.onToggleDrawMode(!this.drawMode);
            })
        }
        .position({ x: 12, y: 12 })
      }

      if (this.showTextDialog) {
        Column({ space: 10 }) {
          Text(AnnotationStrings.textDialogTitle())
            .fontSize(14)
            .fontWeight(FontWeight.Bold)
            .fontColor(paletteForMode(this.themeMode).text)
            .width('100%')

          TextInput({
            placeholder: AnnotationStrings.textPlaceholder(),
            text: this.pendingText
          })
            .height(38)
            .fontSize(13)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(10)
            .onChange((val: string) => {
              this.pendingText = val;
            })

          Row({ space: 8 }) {
            Button(AnnotationStrings.cancel())
              .layoutWeight(1)
              .height(34)
              .fontSize(12)
              .fontColor(paletteForMode(this.themeMode).textSub)
              .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
              .borderRadius(10)
              .onClick(() => {
                this.showTextDialog = false;
              })

            Button(AnnotationStrings.confirm())
              .layoutWeight(1)
              .height(34)
              .fontSize(12)
              .fontColor(paletteForMode(this.themeMode).onAccent)
              .backgroundColor(paletteForMode(this.themeMode).accent)
              .borderRadius(10)
              .onClick(() => {
                const text: string = this.pendingText.trim();
                this.showTextDialog = false;
                if (text.length > 0) {
                  this.commitItem({
                    id: `ann_txt_${Date.now()}`,
                    authorId: this.localIdentity,
                    tool: AnnotationUiTool.TEXT,
                    colorArgb: this.selectedColorArgb,
                    widthNormalized: this.selectedWidthNorm,
                    points: [this.pendingTextPoint],
                    text: text,
                    targetStreamId: this.targetStreamId
                  });
                }
              })
          }
          .width('100%')
        }
        .width(268)
        .padding(14)
        .margin({ bottom: 132 })
        .borderRadius(16)
        .backgroundColor(paletteForMode(this.themeMode).surface)
        .border({ width: 1, color: paletteForMode(this.themeMode).border })
        .shadow({ radius: 18, color: '#66000000', offsetX: 0, offsetY: 6 })
      }

      // Floating compact annotation dock (hidden when dedicated toolbar SubWindow owns controls)
      if (!this.hideBottomToolbar) {
        Column({ space: 6 }) {
          Scroll() {
            Row({ space: 6 }) {
              this.renderToolBtn(AnnotationUiTool.PEN, AnnotationStrings.toolPen())
              this.renderToolBtn(AnnotationUiTool.HIGHLIGHT, AnnotationStrings.toolHighlight())
              this.renderToolBtn(AnnotationUiTool.LINE, AnnotationStrings.toolLine())
              this.renderToolBtn(AnnotationUiTool.RECTANGLE, AnnotationStrings.toolRect())
              this.renderToolBtn(AnnotationUiTool.ELLIPSE, AnnotationStrings.toolEllipse())
              this.renderToolBtn(AnnotationUiTool.ARROW, AnnotationStrings.toolArrow())
              this.renderToolBtn(AnnotationUiTool.TEXT, AnnotationStrings.toolText())
              this.renderToolBtn(AnnotationUiTool.ERASER, AnnotationStrings.toolEraser())
              this.renderToolBtn(AnnotationUiTool.LASER, AnnotationStrings.toolLaser())
            }
            .padding({ left: 2, right: 2 })
          }
          .scrollable(ScrollDirection.Horizontal)
          .scrollBar(BarState.Off)
          .width('100%')
          .height(32)

          Row({ space: 6 }) {
            this.renderColorDot(0xFFEF4444, '#FFEF4444')
            this.renderColorDot(0xFF2DD4BF, '#FF2DD4BF')
            this.renderColorDot(0xFFF59E0B, '#FFF59E0B')
            this.renderColorDot(0xFF38BDF8, '#FF38BDF8')
            this.renderColorDot(0xFFFFFFFF, '#FFFFFFFF')
            this.renderColorDot(0xFF10B981, '#FF10B981')

            Blank()

            this.renderWidthDot(0.0035, 5)
            this.renderWidthDot(0.0055, 8)
            this.renderWidthDot(0.0095, 11)
          }
          .width('100%')

          Row({ space: 6 }) {
            Blank()

            Button(this.drawMode ? AnnotationStrings.passThroughLabel() : AnnotationStrings.drawModeLabel())
              .height(28)
              .fontSize(10)
              .fontColor('#FF0B111A')
              .backgroundColor(this.drawMode ? '#FFF59E0B' : '#FF2DD4BF')
              .borderRadius(10)
              .padding({ left: 8, right: 8 })
              .onClick(() => {
                this.onToggleDrawMode(!this.drawMode);
              })

            Button(AnnotationStrings.undo())
              .height(28)
              .fontSize(10)
              .fontColor('#FFFFFFFF')
              .backgroundColor('#2EFFFFFF')
              .borderRadius(10)
              .padding({ left: 8, right: 8 })
              .onClick(() => {
                this.performUndo();
              })

            Button(AnnotationStrings.clear())
              .height(28)
              .fontSize(10)
              .fontColor('#FFFFFFFF')
              .backgroundColor('#66EF4444')
              .borderRadius(10)
              .padding({ left: 8, right: 8 })
              .onClick(() => {
                this.performClear();
              })

            Button(AnnotationStrings.exit())
              .height(28)
              .fontSize(10)
              .fontColor('#FFFFFFFF')
              .backgroundColor('#FFEF4444')
              .borderRadius(10)
              .padding({ left: 8, right: 8 })
              .onClick(() => {
                this.onExit();
              })
          }
          .width('100%')
        }
        .id(CohavoraTestTags.MEETING_SHARE_ANNOTATION_BAR)
        .width('100%')
        .constraintSize({ maxWidth: 520 })
        .padding({ left: 10, right: 10, top: 8, bottom: 8 })
        .margin({ left: 10, right: 10, bottom: 32 })
        .borderRadius(18)
        .backgroundColor('#E6111824')
        .border({ width: 1, color: '#38FFFFFF' })
        .shadow({ radius: 14, color: '#55000000', offsetX: 0, offsetY: 4 })
      }
    }
    .width('100%')
    .height('100%')
    .hitTestBehavior(
      this.hideBottomToolbar
        ? HitTestMode.None
        : (this.drawMode ? HitTestMode.Default : HitTestMode.Transparent)
    )
  }
}

@Component
export struct ShareAnnotationOverlay {
  @Prop roomHandle: number = 0;
  @Prop localIdentity: string = 'local';
  @Prop targetStreamId: string = 'screen_share';
  @Prop drawMode: boolean = true;
  @Prop hideBottomToolbar: boolean = false;
  @Prop contentWidth: number = 0;
  @Prop contentHeight: number = 0;
  @Prop viewportScale: number = 1.0;
  @Prop viewportOffsetX: number = 0;
  @Prop viewportOffsetY: number = 0;
  annotationBus: AnnotationSyncBus | null = null;
  onToggleDrawMode: (nextDrawMode: boolean) => void = (_m: boolean) => {};
  onExit: () => void = () => {};

  build() {
    ShareAnnotationCanvasStage({
      roomHandle: this.roomHandle,
      localIdentity: this.localIdentity,
      targetStreamId: this.targetStreamId,
      drawMode: this.drawMode,
      hideBottomToolbar: this.hideBottomToolbar,
      readOnly: this.hideBottomToolbar,
      showGlowingToggleBall: false,
      contentWidth: this.contentWidth,
      contentHeight: this.contentHeight,
      viewportScale: this.viewportScale,
      viewportOffsetX: this.viewportOffsetX,
      viewportOffsetY: this.viewportOffsetY,
      annotationBus: this.annotationBus,
      onToggleDrawMode: this.onToggleDrawMode,
      onExit: this.onExit
    })
  }
}
