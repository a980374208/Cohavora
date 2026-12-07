// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { UIContext } from '@kit.ArkUI';
import { image } from '@kit.ImageKit';
import {
  AppearanceMode,
  CohavoraLazyDataSource,
  WhiteboardPoint,
  WhiteboardScene,
  WhiteboardStroke,
  WhiteboardTool
} from 'core_model';
import {
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraOutlineButton,
  CohavoraTestTags,
  StatusBadgePill,
  StatusBadgeTone,
  argbIntToCssRgba,
  paletteForMode
} from 'core_designsystem';
import { MeetingRoomEngine, OhosFileExporter } from 'core_media';
import { WhiteboardStrings } from './WhiteboardStrings';

export enum WhiteboardUiTool {
  PEN = 'pen',
  HIGHLIGHTER = 'highlighter',
  LASER_POINTER = 'laser_pointer',
  LINE = 'line',
  ARROW = 'arrow',
  RECTANGLE = 'rectangle',
  ELLIPSE = 'ellipse',
  TEXT = 'text',
  ERASER = 'eraser',
  SELECT_MOVE = 'select_move',
  PAN = 'pan'
}

export interface WhiteboardItemUi {
  id: string;
  pageId: string;
  authorId: string;
  tool: WhiteboardUiTool;
  colorArgb: number;
  widthNormalized: number;
  points: Array<WhiteboardPoint>;
  text: string;
  createdAtMs: number;
}

export interface WhiteboardPageUi {
  pageId: string;
  index: number;
  title: string;
  items: Array<WhiteboardItemUi>;
  redoItems: Array<WhiteboardItemUi>;
}

export interface WhiteboardPageTabUi {
  pageId: string;
  index: number;
  label: string;
  active: boolean;
}

function copyPoints(points: Array<WhiteboardPoint>): Array<WhiteboardPoint> {
  const out: Array<WhiteboardPoint> = [];
  for (let i = 0; i < points.length; i++) {
    out.push({ x: points[i].x, y: points[i].y, pressure: points[i].pressure });
  }
  return out;
}

function copyWhiteboardItem(src: WhiteboardItemUi): WhiteboardItemUi {
  return {
    id: src.id,
    pageId: src.pageId,
    authorId: src.authorId,
    tool: src.tool,
    colorArgb: src.colorArgb,
    widthNormalized: src.widthNormalized,
    points: copyPoints(src.points),
    text: src.text,
    createdAtMs: src.createdAtMs
  };
}

function mapCoreToolToUi(tool: WhiteboardTool): WhiteboardUiTool {
  switch (tool) {
    case WhiteboardTool.HIGHLIGHTER:
      return WhiteboardUiTool.HIGHLIGHTER;
    case WhiteboardTool.ERASER:
      return WhiteboardUiTool.ERASER;
    case WhiteboardTool.LINE:
      return WhiteboardUiTool.LINE;
    case WhiteboardTool.RECTANGLE:
      return WhiteboardUiTool.RECTANGLE;
    case WhiteboardTool.ELLIPSE:
      return WhiteboardUiTool.ELLIPSE;
    case WhiteboardTool.LASER_POINTER:
      return WhiteboardUiTool.LASER_POINTER;
    case WhiteboardTool.ARROW:
      return WhiteboardUiTool.ARROW;
    case WhiteboardTool.TEXT:
      return WhiteboardUiTool.TEXT;
    default:
      return WhiteboardUiTool.PEN;
  }
}

function mapUiToolToCore(tool: WhiteboardUiTool): WhiteboardTool | null {
  switch (tool) {
    case WhiteboardUiTool.PEN:
      return WhiteboardTool.PEN;
    case WhiteboardUiTool.HIGHLIGHTER:
      return WhiteboardTool.HIGHLIGHTER;
    case WhiteboardUiTool.ERASER:
      return WhiteboardTool.ERASER;
    case WhiteboardUiTool.LINE:
      return WhiteboardTool.LINE;
    case WhiteboardUiTool.ARROW:
      return WhiteboardTool.ARROW;
    case WhiteboardUiTool.RECTANGLE:
      return WhiteboardTool.RECTANGLE;
    case WhiteboardUiTool.ELLIPSE:
      return WhiteboardTool.ELLIPSE;
    case WhiteboardUiTool.LASER_POINTER:
      return WhiteboardTool.LASER_POINTER;
    case WhiteboardUiTool.TEXT:
      return WhiteboardTool.TEXT;
    default:
      return null;
  }
}

@Reusable
@Component
struct WhiteboardPageTabItem {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Prop pageId: string = '';
  @Prop label: string = '';
  @Prop active: boolean = false;
  onSelect: (pageId: string) => void = (_id: string) => {};

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const pid = params['pageId'];
    if (typeof pid === 'string') {
      this.pageId = pid;
    }
    const lbl = params['label'];
    if (typeof lbl === 'string') {
      this.label = lbl;
    }
    const act = params['active'];
    if (typeof act === 'boolean') {
      this.active = act;
    }
  }

  build() {
    Button(this.label)
      .height(32)
      .fontSize(12)
      .fontWeight(this.active ? FontWeight.Bold : FontWeight.Normal)
      .fontColor(this.active ? paletteForMode(this.themeMode).onAccent : paletteForMode(this.themeMode).textSub)
      .backgroundColor(this.active ? paletteForMode(this.themeMode).accent : paletteForMode(this.themeMode).surfaceAlt)
      .borderRadius(999)
      .padding({ left: 12, right: 12 })
      .onClick(() => {
        this.onSelect(this.pageId);
      })
  }
}

@Component
export struct WhiteboardScreen {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;

  @Prop roomHandle: number = 0;
  @Prop localIdentity: string = 'local';
  @Prop isHost: boolean = true;
  meetingEngine: MeetingRoomEngine | null = null;
  onClose: () => void = () => {};

  @State selectedTool: WhiteboardUiTool = WhiteboardUiTool.PEN;
  @State selectedColorArgb: number = 0xFF2DD4BF;
  @State selectedWidthNorm: number = 0.0055;
  @State isBlackboard: boolean = true;
  @State hostCollabLocked: boolean = false;
  @State activePageId: string = 'page-1';
  @State selectedMoveId: string = '';
  @State showTextPrompt: boolean = false;
  @State pendingTextPoint: WhiteboardPoint = { x: 0.5, y: 0.5, pressure: 1.0 };
  @State pendingTextValue: string = '';
  @State canvasWidth: number = 1;
  @State canvasHeight: number = 1;
  @State viewportScale: number = 1.0;
  @State viewportOffsetX: number = 0;
  @State viewportOffsetY: number = 0;
  @State exportStatusToast: string = '';

  private activeDraft: WhiteboardItemUi | null = null;
  private laserPoint: WhiteboardPoint | null = null;

  private pages: Array<WhiteboardPageUi> = [];
  private pinchBaseScale: number = 1.0;
  private panBaseX: number = 0;
  private panBaseY: number = 0;
  private pageTabDataSource: CohavoraLazyDataSource<WhiteboardPageTabUi> =
    new CohavoraLazyDataSource<WhiteboardPageTabUi>();
  private canvasSettings: RenderingContextSettings = new RenderingContextSettings(true);
  private ctx: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.canvasSettings);
  private committedCanvas: OffscreenCanvas | null = null;
  private committedCtx: OffscreenCanvasRenderingContext2D | null = null;
  private committedBitmap: ImageBitmap | null = null;
  private committedDirty: boolean = true;
  private committedW: number = 0;
  private committedH: number = 0;
  private sceneListener: ((scene: WhiteboardScene) => void) | null = null;
  private dragAnchorNorm: WhiteboardPoint | null = null;

  aboutToAppear(): void {
    if (this.pages.length === 0) {
      this.pages.push({
        pageId: 'page-1',
        index: 1,
        title: WhiteboardStrings.pageLabel(1),
        items: [],
        redoItems: []
      });
      this.activePageId = 'page-1';
    }
    this.syncFromEngine();
    if (this.meetingEngine !== null) {
      const listener = (scene: WhiteboardScene) => {
        this.mergeEngineScene(scene);
      };
      this.sceneListener = listener;
      this.meetingEngine.addWhiteboardListener(listener);
    }
    this.refreshPageTabs();
  }

  aboutToDisappear(): void {
    this.releaseCommittedLayer();
    if (this.meetingEngine !== null && this.sceneListener !== null) {
      this.meetingEngine.removeWhiteboardListener(this.sceneListener);
    }
    this.sceneListener = null;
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

  private syncFromEngine(): void {
    if (this.meetingEngine === null) {
      return;
    }
    const scene: WhiteboardScene = this.meetingEngine.getWhiteboardScene();
    this.mergeEngineScene(scene);
  }

  private mergeEngineScene(scene: WhiteboardScene): void {
    if (scene.pages.length === 0) {
      this.redrawCanvas();
      return;
    }
    for (let i = 0; i < scene.pages.length; i++) {
      const enginePage = scene.pages[i];
      let targetPage: WhiteboardPageUi | null = this.findPageById(enginePage.pageId);
      if (targetPage === null && i === 0 && this.pages.length > 0) {
        targetPage = this.pages[0];
      }
      if (targetPage === null) {
        targetPage = {
          pageId: enginePage.pageId,
          index: this.pages.length + 1,
          title: enginePage.title.length > 0 ? enginePage.title : WhiteboardStrings.pageLabel(this.pages.length + 1),
          items: [],
          redoItems: []
        };
        this.pages.push(targetPage);
      }
      const merged: Array<WhiteboardItemUi> = [];
      for (let s = 0; s < enginePage.strokes.length; s++) {
        const st: WhiteboardStroke = enginePage.strokes[s];
        merged.push({
          id: st.id,
          pageId: targetPage.pageId,
          authorId: st.authorId,
          tool: mapCoreToolToUi(st.tool),
          colorArgb: st.colorArgb,
          widthNormalized: st.widthNormalized,
          points: copyPoints(st.points),
          text: st.text ?? '',
          createdAtMs: st.createdAtMs
        });
      }
      targetPage.items = merged;
    }
    this.refreshPageTabs();
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private findPageById(pageId: string): WhiteboardPageUi | null {
    for (let i = 0; i < this.pages.length; i++) {
      if (this.pages[i].pageId === pageId) {
        return this.pages[i];
      }
    }
    return null;
  }

  private activePage(): WhiteboardPageUi {
    const found: WhiteboardPageUi | null = this.findPageById(this.activePageId);
    if (found !== null) {
      return found;
    }
    return this.pages[0];
  }

  private refreshPageTabs(): void {
    const tabs: Array<WhiteboardPageTabUi> = [];
    for (let i = 0; i < this.pages.length; i++) {
      const p = this.pages[i];
      tabs.push({
        pageId: p.pageId,
        index: p.index,
        label: WhiteboardStrings.pageLabel(p.index),
        active: p.pageId === this.activePageId
      });
    }
    this.pageTabDataSource.updateItems(
      tabs,
      (item: WhiteboardPageTabUi) => item.pageId,
      (a: WhiteboardPageTabUi, b: WhiteboardPageTabUi) => a.active === b.active && a.label === b.label
    );
  }

  private canDraw(): boolean {
    return this.isHost || !this.hostCollabLocked;
  }

  private addNewPage(): void {
    if (!this.canDraw()) {
      return;
    }
    const nextIdx: number = this.pages.length + 1;
    const nextId: string = `page-${nextIdx}`;
    this.pages.push({
      pageId: nextId,
      index: nextIdx,
      title: WhiteboardStrings.pageLabel(nextIdx),
      items: [],
      redoItems: []
    });
    this.activePageId = nextId;
    this.selectedMoveId = '';
    this.refreshPageTabs();
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private switchPage(pageId: string): void {
    this.activePageId = pageId;
    this.selectedMoveId = '';
    this.refreshPageTabs();
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private commitItem(item: WhiteboardItemUi): void {
    const page: WhiteboardPageUi = this.activePage();
    page.items.push(item);
    page.redoItems = [];
    const coreTool: WhiteboardTool | null = mapUiToolToCore(item.tool);
    if (this.meetingEngine !== null && coreTool !== null && item.pageId === 'page-1') {
      const stroke: WhiteboardStroke = {
        id: item.id,
        authorId: item.authorId,
        tool: coreTool,
        colorArgb: item.colorArgb,
        widthNormalized: item.widthNormalized,
        points: copyPoints(item.points),
        createdAtMs: item.createdAtMs,
        text: item.text
      };
      this.meetingEngine.addWhiteboardStroke(stroke);
    }
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private performUndo(): void {
    if (!this.canDraw()) {
      return;
    }
    const page: WhiteboardPageUi = this.activePage();
    if (page.items.length === 0) {
      return;
    }
    const popped: WhiteboardItemUi | undefined = page.items.pop();
    if (popped !== undefined) {
      page.redoItems.push(popped);
    }
    if (this.meetingEngine !== null && page.pageId === 'page-1') {
      this.meetingEngine.undoWhiteboard();
    }
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private performRedo(): void {
    if (!this.canDraw()) {
      return;
    }
    const page: WhiteboardPageUi = this.activePage();
    if (page.redoItems.length === 0) {
      return;
    }
    const restored: WhiteboardItemUi | undefined = page.redoItems.pop();
    if (restored !== undefined) {
      page.items.push(restored);
    }
    if (this.meetingEngine !== null && page.pageId === 'page-1') {
      this.meetingEngine.redoWhiteboard();
    }
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private performClear(): void {
    if (!this.canDraw()) {
      return;
    }
    const page: WhiteboardPageUi = this.activePage();
    page.items = [];
    page.redoItems = [];
    this.selectedMoveId = '';
    if (this.meetingEngine !== null && page.pageId === 'page-1') {
      this.meetingEngine.clearWhiteboard();
    }
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private toggleHostLock(): void {
    if (!this.isHost) {
      return;
    }
    this.hostCollabLocked = !this.hostCollabLocked;
    if (this.meetingEngine !== null) {
      this.meetingEngine.setWhiteboardLocked(this.hostCollabLocked);
      this.meetingEngine.setWhiteboardWritersOpen(!this.hostCollabLocked);
    }
  }

  private toggleThemeBoard(): void {
    this.isBlackboard = !this.isBlackboard;
    if (this.isBlackboard && (this.selectedColorArgb >>> 0) === 0xFF0F172A) {
      this.selectedColorArgb = 0xFFFFFFFF;
    } else if (!this.isBlackboard && (this.selectedColorArgb >>> 0) === 0xFFFFFFFF) {
      this.selectedColorArgb = 0xFF0F172A;
    }
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private findItemNear(nx: number, ny: number): WhiteboardItemUi | null {
    const page: WhiteboardPageUi = this.activePage();
    const threshold: number = 0.055;
    for (let i = page.items.length - 1; i >= 0; i--) {
      const item = page.items[i];
      for (let p = 0; p < item.points.length; p++) {
        const dx: number = item.points[p].x - nx;
        const dy: number = item.points[p].y - ny;
        if (Math.sqrt(dx * dx + dy * dy) <= threshold) {
          return item;
        }
      }
    }
    return null;
  }

  private eraseNear(nx: number, ny: number): void {
    const hit: WhiteboardItemUi | null = this.findItemNear(nx, ny);
    if (hit === null) {
      return;
    }
    const page: WhiteboardPageUi = this.activePage();
    const next: Array<WhiteboardItemUi> = [];
    for (let i = 0; i < page.items.length; i++) {
      if (page.items[i].id !== hit.id) {
        next.push(page.items[i]);
      }
    }
    page.items = next;
    page.redoItems.push(hit);
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private translateSelectedItem(dx: number, dy: number): void {
    if (this.selectedMoveId.length === 0) {
      return;
    }
    const page: WhiteboardPageUi = this.activePage();
    for (let i = 0; i < page.items.length; i++) {
      const item = page.items[i];
      if (item.id === this.selectedMoveId) {
        for (let p = 0; p < item.points.length; p++) {
          item.points[p].x = Math.min(1, Math.max(0, item.points[p].x + dx));
          item.points[p].y = Math.min(1, Math.max(0, item.points[p].y + dy));
        }
        break;
      }
    }
  }

  private toNormPoint(touch: TouchObject): WhiteboardPoint {
    const w: number = Math.max(1, this.canvasWidth);
    const h: number = Math.max(1, this.canvasHeight);
    return {
      x: Math.min(1, Math.max(0, touch.x / w)),
      y: Math.min(1, Math.max(0, touch.y / h)),
      pressure: 1.0
    };
  }

  private handleCanvasTouch(event: TouchEvent): void {
    if (this.selectedTool === WhiteboardUiTool.PAN || !this.canDraw() || event.touches.length === 0) {
      return;
    }
    const pt: WhiteboardPoint = this.toNormPoint(event.touches[0]);

    if (event.type === TouchType.Down) {
      if (this.selectedTool === WhiteboardUiTool.TEXT) {
        this.pendingTextPoint = pt;
        this.pendingTextValue = '';
        this.showTextPrompt = true;
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.ERASER) {
        this.eraseNear(pt.x, pt.y);
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.SELECT_MOVE) {
        const hit: WhiteboardItemUi | null = this.findItemNear(pt.x, pt.y);
        const nextMoveId: string = hit !== null ? hit.id : '';
        this.dragAnchorNorm = pt;
        if (nextMoveId !== this.selectedMoveId) {
          this.selectedMoveId = nextMoveId;
          this.committedDirty = true;
          this.redrawCanvas();
        }
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.LASER_POINTER) {
        this.laserPoint = pt;
        this.redrawCanvas();
        return;
      }
      this.activeDraft = {
        id: `wb_${Date.now()}_${Math.floor(Math.random() * 10000)}`,
        pageId: this.activePageId,
        authorId: this.localIdentity,
        tool: this.selectedTool,
        colorArgb: this.selectedColorArgb,
        widthNormalized: this.selectedWidthNorm,
        points: [pt],
        text: '',
        createdAtMs: Date.now()
      };
      this.redrawCanvas();
    } else if (event.type === TouchType.Move) {
      if (this.selectedTool === WhiteboardUiTool.ERASER) {
        this.eraseNear(pt.x, pt.y);
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.SELECT_MOVE && this.dragAnchorNorm !== null) {
        const dx: number = pt.x - this.dragAnchorNorm.x;
        const dy: number = pt.y - this.dragAnchorNorm.y;
        this.dragAnchorNorm = pt;
        if (this.selectedMoveId.length > 0 && (dx !== 0 || dy !== 0)) {
          this.translateSelectedItem(dx, dy);
          this.committedDirty = true;
          this.redrawCanvas();
        }
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.LASER_POINTER) {
        this.laserPoint = pt;
        this.redrawCanvas();
        return;
      }
      if (this.activeDraft !== null) {
        const isFreehand: boolean =
          this.activeDraft.tool === WhiteboardUiTool.PEN ||
          this.activeDraft.tool === WhiteboardUiTool.HIGHLIGHTER;
        if (isFreehand) {
          if (this.activeDraft.points.length > 0) {
            const lastPt: WhiteboardPoint = this.activeDraft.points[this.activeDraft.points.length - 1];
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
        this.redrawCanvas();
      }
    } else if (event.type === TouchType.Up || event.type === TouchType.Cancel) {
      if (this.selectedTool === WhiteboardUiTool.LASER_POINTER) {
        this.laserPoint = null;
        this.redrawCanvas();
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.SELECT_MOVE) {
        this.dragAnchorNorm = null;
        return;
      }
      if (this.activeDraft !== null) {
        const finished: WhiteboardItemUi = copyWhiteboardItem(this.activeDraft);
        this.activeDraft = null;
        if (finished.points.length === 1) {
          finished.points.push({
            x: Math.min(1, finished.points[0].x + 0.002),
            y: Math.min(1, finished.points[0].y + 0.002),
            pressure: 1.0
          });
        }
        this.commitItem(finished);
      }
    }
  }

  private drawItem(targetCtx: CanvasRenderer, item: WhiteboardItemUi, w: number, h: number): void {
    if (item.points.length === 0) {
      return;
    }
    const strokeWidthPx: number = Math.max(2, item.widthNormalized * Math.min(w, h));
    targetCtx.save();
    targetCtx.lineCap = 'round';
    targetCtx.lineJoin = 'round';
    targetCtx.globalAlpha = 1.0;

    if (item.tool === WhiteboardUiTool.TEXT) {
      const pt = item.points[0];
      const fontSize: number = Math.max(15, Math.round(strokeWidthPx * 4.2));
      targetCtx.font = `600 ${fontSize}px sans-serif`;
      targetCtx.fillStyle = argbIntToCssRgba(item.colorArgb);
      targetCtx.fillText(item.text, pt.x * w, pt.y * h);
      if (item.id === this.selectedMoveId) {
        targetCtx.strokeStyle = '#FF2DD4BF';
        targetCtx.lineWidth = 1.5;
        targetCtx.setLineDash([5, 4]);
        targetCtx.strokeRect(
          pt.x * w - 6,
          pt.y * h - fontSize,
          Math.max(80, item.text.length * fontSize * 0.65),
          fontSize + 10
        );
      }
      targetCtx.restore();
      return;
    }

    if (item.tool === WhiteboardUiTool.HIGHLIGHTER) {
      targetCtx.strokeStyle = argbIntToCssRgba(item.colorArgb, 0.35);
      targetCtx.lineWidth = strokeWidthPx * 2.8;
    } else if (item.tool === WhiteboardUiTool.ERASER) {
      targetCtx.strokeStyle = this.isBlackboard ? '#FF101722' : '#FFFDFDFD';
      targetCtx.lineWidth = strokeWidthPx * 3.0;
    } else {
      targetCtx.strokeStyle = argbIntToCssRgba(item.colorArgb);
      targetCtx.lineWidth = strokeWidthPx;
    }

    const first = item.points[0];
    const last = item.points[item.points.length - 1];

    if (item.tool === WhiteboardUiTool.RECTANGLE) {
      const left: number = Math.min(first.x, last.x) * w;
      const top: number = Math.min(first.y, last.y) * h;
      const rw: number = Math.abs(last.x - first.x) * w;
      const rh: number = Math.abs(last.y - first.y) * h;
      targetCtx.strokeRect(left, top, rw, rh);
    } else if (item.tool === WhiteboardUiTool.ELLIPSE) {
      const cx: number = ((first.x + last.x) * 0.5) * w;
      const cy: number = ((first.y + last.y) * 0.5) * h;
      const rx: number = Math.max(1, Math.abs(last.x - first.x) * 0.5 * w);
      const ry: number = Math.max(1, Math.abs(last.y - first.y) * 0.5 * h);
      targetCtx.beginPath();
      targetCtx.ellipse(cx, cy, rx, ry, 0, 0, Math.PI * 2);
      targetCtx.stroke();
    } else if (item.tool === WhiteboardUiTool.LINE) {
      targetCtx.beginPath();
      targetCtx.moveTo(first.x * w, first.y * h);
      targetCtx.lineTo(last.x * w, last.y * h);
      targetCtx.stroke();
    } else if (item.tool === WhiteboardUiTool.ARROW) {
      const x1: number = first.x * w;
      const y1: number = first.y * h;
      const x2: number = last.x * w;
      const y2: number = last.y * h;
      targetCtx.beginPath();
      targetCtx.moveTo(x1, y1);
      targetCtx.lineTo(x2, y2);
      targetCtx.stroke();
      const angle: number = Math.atan2(y2 - y1, x2 - x1);
      const headLen: number = Math.max(12, strokeWidthPx * 3.2);
      targetCtx.beginPath();
      targetCtx.moveTo(x2, y2);
      targetCtx.lineTo(x2 - headLen * Math.cos(angle - Math.PI / 6), y2 - headLen * Math.sin(angle - Math.PI / 6));
      targetCtx.moveTo(x2, y2);
      targetCtx.lineTo(x2 - headLen * Math.cos(angle + Math.PI / 6), y2 - headLen * Math.sin(angle + Math.PI / 6));
      targetCtx.stroke();
    } else {
      targetCtx.beginPath();
      targetCtx.moveTo(first.x * w, first.y * h);
      for (let i = 1; i < item.points.length; i++) {
        targetCtx.lineTo(item.points[i].x * w, item.points[i].y * h);
      }
      targetCtx.stroke();
    }

    if (item.id === this.selectedMoveId) {
      let minX: number = 1;
      let minY: number = 1;
      let maxX: number = 0;
      let maxY: number = 0;
      for (let i = 0; i < item.points.length; i++) {
        minX = Math.min(minX, item.points[i].x);
        minY = Math.min(minY, item.points[i].y);
        maxX = Math.max(maxX, item.points[i].x);
        maxY = Math.max(maxY, item.points[i].y);
      }
      targetCtx.strokeStyle = '#FF2DD4BF';
      targetCtx.lineWidth = 1.5;
      targetCtx.setLineDash([6, 4]);
      targetCtx.strokeRect(
        minX * w - 8,
        minY * h - 8,
        Math.max(24, (maxX - minX) * w + 16),
        Math.max(24, (maxY - minY) * h + 16)
      );
    }
    targetCtx.restore();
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
    offCtx.fillStyle = this.isBlackboard ? '#FF101722' : '#FFFDFDFD';
    offCtx.fillRect(0, 0, w, h);

    // Subtle grid lines batched into a single path
    offCtx.save();
    offCtx.strokeStyle = this.isBlackboard ? 'rgba(255,255,255,0.05)' : 'rgba(15,23,42,0.05)';
    offCtx.lineWidth = 1;
    offCtx.beginPath();
    const step: number = 36;
    for (let x = step; x < w; x += step) {
      offCtx.moveTo(x, 0);
      offCtx.lineTo(x, h);
    }
    for (let y = step; y < h; y += step) {
      offCtx.moveTo(0, y);
      offCtx.lineTo(w, y);
    }
    offCtx.stroke();
    offCtx.restore();

    const page: WhiteboardPageUi = this.activePage();
    for (let i = 0; i < page.items.length; i++) {
      this.drawItem(offCtx, page.items[i], w, h);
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

  private redrawCanvas(): void {
    const w: number = this.canvasWidth;
    const h: number = this.canvasHeight;
    if (w <= 1 || h <= 1) {
      return;
    }
    if (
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
    if (this.activeDraft !== null) {
      this.drawItem(this.ctx, this.activeDraft, w, h);
    }
    if (this.laserPoint !== null) {
      const lx: number = this.laserPoint.x * w;
      const ly: number = this.laserPoint.y * h;
      this.ctx.save();
      this.ctx.fillStyle = 'rgba(239, 68, 68, 0.28)';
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

  private resetViewportTransform(): void {
    this.viewportScale = 1.0;
    this.viewportOffsetX = 0;
    this.viewportOffsetY = 0;
  }

  private async exportWhiteboardPng(): Promise<void> {
    let pm: image.PixelMap | null = null;
    let packer: image.ImagePacker | null = null;
    try {
      const uiCtx: UIContext = this.getUIContext();
      const ctx = uiCtx.getHostContext() as common.UIAbilityContext;
      pm = await uiCtx.getComponentSnapshot().get('cohavora_whiteboard_canvas');
      packer = image.createImagePacker();
      const buf: ArrayBuffer = await packer.packing(pm, {
        format: 'image/png',
        quality: 100
      });
      const saved: string = await OhosFileExporter.saveBytesWithPicker(
        ctx,
        `cohavora_whiteboard_${Date.now()}.png`,
        new Uint8Array(buf)
      );
      if (saved.length > 0) {
        this.exportStatusToast = WhiteboardStrings.exportPngSaved();
        setTimeout(() => {
          this.exportStatusToast = '';
        }, 2200);
      }
    } catch (_err) {
    } finally {
      if (packer !== null) {
        try {
          await packer.release();
        } catch (_pErr) {}
      }
      if (pm !== null) {
        try {
          await pm.release();
        } catch (_mErr) {}
      }
    }
  }

  @Builder
  private renderToolChip(tool: WhiteboardUiTool, label: string, tagSuffix: string) {
    Button(label)
      .id(`${CohavoraTestTags.MEETING_WHITEBOARD_BTN}_${tagSuffix}`)
      .height(34)
      .fontSize(12)
      .fontWeight(this.selectedTool === tool ? FontWeight.Bold : FontWeight.Normal)
      .fontColor(
        this.selectedTool === tool
          ? paletteForMode(this.themeMode).onAccent
          : paletteForMode(this.themeMode).text
      )
      .backgroundColor(
        this.selectedTool === tool
          ? paletteForMode(this.themeMode).accent
          : paletteForMode(this.themeMode).surfaceAlt
      )
      .borderRadius(12)
      .padding({ left: 10, right: 10 })
      .onClick(() => {
        this.selectedTool = tool;
      })
  }

  @Builder
  private renderColorSwatch(colorArgb: number, hexCss: string) {
    Stack() {
      Circle()
        .width(24)
        .height(24)
        .fill(hexCss)
        .border({
          width: (this.selectedColorArgb >>> 0) === (colorArgb >>> 0) ? 2.5 : 1,
          color: (this.selectedColorArgb >>> 0) === (colorArgb >>> 0)
            ? paletteForMode(this.themeMode).accent
            : '#4494A3B8'
        })
    }
    .width(30)
    .height(30)
    .onClick(() => {
      this.selectedColorArgb = colorArgb;
    })
  }

  @Builder
  private renderWidthChip(widthNorm: number, dotSize: number) {
    Stack() {
      Circle()
        .width(dotSize)
        .height(dotSize)
        .fill(
          Math.abs(this.selectedWidthNorm - widthNorm) < 0.0005
            ? paletteForMode(this.themeMode).accent
            : paletteForMode(this.themeMode).textSub
        )
    }
    .width(30)
    .height(30)
    .borderRadius(15)
    .backgroundColor(
      Math.abs(this.selectedWidthNorm - widthNorm) < 0.0005
        ? paletteForMode(this.themeMode).accentSoft
        : paletteForMode(this.themeMode).surfaceAlt
    )
    .onClick(() => {
      this.selectedWidthNorm = widthNorm;
    })
  }

  build() {
    Column({ space: 10 }) {
      // Top navigation & whiteboard actions
      Row({ space: 8 }) {
        CohavoraOutlineButton({
          label: WhiteboardStrings.back(),
          btnHeight: 34,
          onAction: () => {
            this.onClose();
          }
        })
        .width(74)

        Text(WhiteboardStrings.title())
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(paletteForMode(this.themeMode).text)
          .layoutWeight(1)
          .maxLines(1)

        Button(WhiteboardStrings.exportPng())
          .height(32)
          .fontSize(11)
          .fontColor(paletteForMode(this.themeMode).accent)
          .backgroundColor(paletteForMode(this.themeMode).accentSoft)
          .borderRadius(999)
          .onClick(() => {
            this.exportWhiteboardPng();
          })

        Button(this.isBlackboard ? WhiteboardStrings.blackboard() : WhiteboardStrings.whitepaper())
          .height(32)
          .fontSize(11)
          .fontColor(paletteForMode(this.themeMode).text)
          .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
          .borderRadius(999)
          .onClick(() => {
            this.toggleThemeBoard();
          })

        if (this.isHost) {
          Button(this.hostCollabLocked ? WhiteboardStrings.hostLockOn() : WhiteboardStrings.hostLockOff())
            .height(32)
            .fontSize(11)
            .fontColor(this.hostCollabLocked ? '#FFFFFFFF' : paletteForMode(this.themeMode).accent)
            .backgroundColor(
              this.hostCollabLocked
                ? paletteForMode(this.themeMode).warning
                : paletteForMode(this.themeMode).accentSoft
            )
            .borderRadius(999)
            .onClick(() => {
              this.toggleHostLock();
            })
        } else if (this.hostCollabLocked) {
          StatusBadgePill({
            text: WhiteboardStrings.readOnlyHint(),
            tone: StatusBadgeTone.WARNING
          })
        }
      }
      .width('100%')
      .padding({ top: Math.max(10, this.topAvoidInsetVp + 6) })

      // Multi-page switcher bar (MVD List + LazyForEach)
      Row({ space: 8 }) {
        List({ space: 6 }) {
          LazyForEach(
            this.pageTabDataSource,
            (tab: WhiteboardPageTabUi) => {
              ListItem() {
                WhiteboardPageTabItem({
                  pageId: tab.pageId,
                  label: tab.label,
                  active: tab.active,
                  onSelect: (pid: string) => {
                    this.switchPage(pid);
                  }
                })
                .reuseId('wb_page_chip')
              }
            },
            (tab: WhiteboardPageTabUi) => `${tab.pageId}_${tab.active}`
          )
        }
        .listDirection(Axis.Horizontal)
        .scrollBar(BarState.Off)
        .height(34)
        .layoutWeight(1)
        .cachedCount(3)

        Button(WhiteboardStrings.addPage())
          .height(32)
          .width(36)
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(paletteForMode(this.themeMode).onAccent)
          .backgroundColor(paletteForMode(this.themeMode).accent)
          .borderRadius(999)
          .enabled(this.canDraw())
          .onClick(() => {
            this.addNewPage();
          })
      }
      .width('100%')

      // Main Canvas stage + PAN zoom/drag gestures + optional text overlay prompt
      Stack({ alignContent: Alignment.Center }) {
        Canvas(this.ctx)
          .id('cohavora_whiteboard_canvas')
          .width('100%')
          .height('100%')
          .borderRadius(16)
          .scale({ x: this.viewportScale, y: this.viewportScale })
          .translate({ x: this.viewportOffsetX, y: this.viewportOffsetY })
          .onReady(() => {
            this.redrawCanvas();
          })
          .onSizeChange((_oldSize: SizeOptions, newSize: SizeOptions) => {
            const w: number = Number(newSize.width);
            const h: number = Number(newSize.height);
            if (w > 1 && h > 1 && (w !== this.canvasWidth || h !== this.canvasHeight)) {
              this.canvasWidth = w;
              this.canvasHeight = h;
              this.committedDirty = true;
              this.redrawCanvas();
            }
          })
          .onTouch((event: TouchEvent) => {
            this.handleCanvasTouch(event);
          })

        if (
          Math.abs(this.viewportScale - 1.0) > 0.05 ||
          Math.abs(this.viewportOffsetX) > 2 ||
          Math.abs(this.viewportOffsetY) > 2
        ) {
          Button(`${this.viewportScale.toFixed(1)}x · ${WhiteboardStrings.resetZoom()}`)
            .height(28)
            .fontSize(11)
            .fontColor('#FFFFFFFF')
            .backgroundColor('#AA0B111A')
            .borderRadius(999)
            .position({ x: 12, y: 12 })
            .onClick(() => {
              this.resetViewportTransform();
            })
        }

        if (this.exportStatusToast.length > 0) {
          Text(this.exportStatusToast)
            .fontSize(12)
            .fontColor('#FFFFFFFF')
            .padding({ left: 14, right: 14, top: 8, bottom: 8 })
            .borderRadius(999)
            .backgroundColor('#CC0B111A')
            .position({ x: 12, y: 48 })
        }

        if (this.showTextPrompt) {
          Column({ space: 10 }) {
            Text(WhiteboardStrings.textDialogTitle())
              .fontSize(14)
              .fontWeight(FontWeight.Bold)
              .fontColor(paletteForMode(this.themeMode).text)
              .width('100%')

            TextInput({
              placeholder: WhiteboardStrings.textPlaceholder(),
              text: this.pendingTextValue
            })
              .height(40)
              .fontSize(14)
              .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
              .borderRadius(12)
              .onChange((val: string) => {
                this.pendingTextValue = val;
              })

            Row({ space: 8 }) {
              Button(WhiteboardStrings.cancel())
                .layoutWeight(1)
                .height(36)
                .fontSize(12)
                .fontColor(paletteForMode(this.themeMode).textSub)
                .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
                .borderRadius(12)
                .onClick(() => {
                  this.showTextPrompt = false;
                })

              Button(WhiteboardStrings.insertAction())
                .layoutWeight(1)
                .height(36)
                .fontSize(12)
                .fontColor(paletteForMode(this.themeMode).onAccent)
                .backgroundColor(paletteForMode(this.themeMode).accent)
                .borderRadius(12)
                .onClick(() => {
                  const trimmed: string = this.pendingTextValue.trim();
                  this.showTextPrompt = false;
                  if (trimmed.length > 0) {
                    this.commitItem({
                      id: `wb_txt_${Date.now()}`,
                      pageId: this.activePageId,
                      authorId: this.localIdentity,
                      tool: WhiteboardUiTool.TEXT,
                      colorArgb: this.selectedColorArgb,
                      widthNormalized: this.selectedWidthNorm,
                      points: [this.pendingTextPoint],
                      text: trimmed,
                      createdAtMs: Date.now()
                    });
                  }
                })
            }
            .width('100%')
          }
          .width(280)
          .padding(14)
          .borderRadius(16)
          .backgroundColor(paletteForMode(this.themeMode).surface)
          .border({ width: 1, color: paletteForMode(this.themeMode).border })
          .shadow({ radius: 20, color: '#55000000', offsetX: 0, offsetY: 6 })
        }
      }
      .width('100%')
      .layoutWeight(1)
      .borderRadius(16)
      .clip(true)
      .border({ width: 1, color: paletteForMode(this.themeMode).border })
      .gesture(
        GestureGroup(
          GestureMode.Parallel,
          PinchGesture({ fingers: 2 })
            .onActionStart(() => {
              this.pinchBaseScale = this.viewportScale;
            })
            .onActionUpdate((ev: GestureEvent) => {
              if (this.selectedTool !== WhiteboardUiTool.PAN) {
                return;
              }
              this.viewportScale = Math.min(4.0, Math.max(0.5, this.pinchBaseScale * ev.scale));
            }),
          PanGesture({ fingers: 1 })
            .onActionStart(() => {
              this.panBaseX = this.viewportOffsetX;
              this.panBaseY = this.viewportOffsetY;
            })
            .onActionUpdate((ev: GestureEvent) => {
              if (this.selectedTool !== WhiteboardUiTool.PAN) {
                return;
              }
              this.viewportOffsetX = this.panBaseX + ev.offsetX;
              this.viewportOffsetY = this.panBaseY + ev.offsetY;
            })
        )
      )

      // 10-tool horizontal strip (explicit builder chips, zero ForEach)
      Scroll() {
        Row({ space: 6 }) {
          this.renderToolChip(WhiteboardUiTool.PEN, WhiteboardStrings.toolPen(), 'pen')
          this.renderToolChip(WhiteboardUiTool.HIGHLIGHTER, WhiteboardStrings.toolHighlighter(), 'highlight')
          this.renderToolChip(WhiteboardUiTool.LASER_POINTER, WhiteboardStrings.toolLaser(), 'laser')
          this.renderToolChip(WhiteboardUiTool.LINE, WhiteboardStrings.toolLine(), 'line')
          this.renderToolChip(WhiteboardUiTool.ARROW, WhiteboardStrings.toolArrow(), 'arrow')
          this.renderToolChip(WhiteboardUiTool.RECTANGLE, WhiteboardStrings.toolRect(), 'rect')
          this.renderToolChip(WhiteboardUiTool.ELLIPSE, WhiteboardStrings.toolEllipse(), 'ellipse')
          this.renderToolChip(WhiteboardUiTool.TEXT, WhiteboardStrings.toolText(), 'text')
          this.renderToolChip(WhiteboardUiTool.ERASER, WhiteboardStrings.toolEraser(), 'eraser')
          this.renderToolChip(WhiteboardUiTool.SELECT_MOVE, WhiteboardStrings.toolSelectMove(), 'move')
          this.renderToolChip(WhiteboardUiTool.PAN, WhiteboardStrings.toolPan(), 'pan')
        }
        .padding({ left: 4, right: 4 })
      }
      .scrollable(ScrollDirection.Horizontal)
      .scrollBar(BarState.Off)
      .width('100%')
      .height(38)

      // Palette, stroke width & Undo/Redo/Clear bar
      Row({ space: 6 }) {
        this.renderColorSwatch(0xFF2DD4BF, '#FF2DD4BF')
        this.renderColorSwatch(0xFFFFFFFF, '#FFFFFFFF')
        this.renderColorSwatch(0xFF0F172A, '#FF0F172A')
        this.renderColorSwatch(0xFFEF4444, '#FFEF4444')
        this.renderColorSwatch(0xFFF59E0B, '#FFF59E0B')
        this.renderColorSwatch(0xFF38BDF8, '#FF38BDF8')

        Blank()

        this.renderWidthChip(0.0035, 6)
        this.renderWidthChip(0.0065, 10)
        this.renderWidthChip(0.0110, 14)

        Button(WhiteboardStrings.undo())
          .height(30)
          .fontSize(11)
          .fontColor(paletteForMode(this.themeMode).text)
          .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
          .borderRadius(10)
          .padding({ left: 8, right: 8 })
          .enabled(this.canDraw())
          .onClick(() => {
            this.performUndo();
          })

        Button(WhiteboardStrings.redo())
          .height(30)
          .fontSize(11)
          .fontColor(paletteForMode(this.themeMode).text)
          .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
          .borderRadius(10)
          .padding({ left: 8, right: 8 })
          .enabled(this.canDraw())
          .onClick(() => {
            this.performRedo();
          })

        Button(WhiteboardStrings.clear())
          .height(30)
          .fontSize(11)
          .fontColor(paletteForMode(this.themeMode).danger)
          .backgroundColor(paletteForMode(this.themeMode).dangerSoft)
          .borderRadius(10)
          .padding({ left: 8, right: 8 })
          .enabled(this.canDraw())
          .onClick(() => {
            this.performClear();
          })
      }
      .width('100%')
      .padding({ bottom: 6 })
    }
    .width('100%')
    .height('100%')
    .padding({ left: 14, right: 14, bottom: 12 })
    .backgroundColor(paletteForMode(this.themeMode).bg)
  }
}
