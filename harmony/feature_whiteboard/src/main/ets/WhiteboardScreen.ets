// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { UIContext } from '@kit.ArkUI';
import { image } from '@kit.ImageKit';
import { CohavoraLogger } from 'core_kernel';
import {
  AppStrings,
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
import { MeetingRoomEngine, OhosFileExporter, WhiteboardEditTarget } from 'core_media';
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

const DEFAULT_PAGE_WIDTH_UNIT: number = 1920;
const DEFAULT_PAGE_HEIGHT_UNIT: number = 1080;
const MIN_VIEWPORT_SCALE: number = 1.0;
const MAX_VIEWPORT_SCALE: number = 4.0;
const MAX_OFFSCREEN_PAGE_DIM: number = 1920;
const WB_LOG_TAG: string = 'WhiteboardScreen';

export interface WhiteboardPageUi {
  pageId: string;
  index: number;
  title: string;
  width: number;
  height: number;
  items: Array<WhiteboardItemUi>;
  redoItems: Array<WhiteboardItemUi>;
}

interface WhiteboardMoveDraft {
  item: WhiteboardItemUi;
  originalPoints: Array<WhiteboardPoint>;
}

interface WhiteboardPageRect {
  left: number;
  top: number;
  width: number;
  height: number;
}

interface WhiteboardSizeVp {
  width: number;
  height: number;
}

interface PanBounds {
  maxX: number;
  maxY: number;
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
      .accessibilityText(this.label)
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
  @Prop isLandscape: boolean = false;
  meetingEngine: MeetingRoomEngine | null = null;
  onToggleLandscape: (landscape: boolean) => void = (_landscape: boolean) => {};
  onClose: () => void = () => {};

  @State selectedTool: WhiteboardUiTool = WhiteboardUiTool.PEN;
  @State selectedColorArgb: number = 0xFF2DD4BF;
  @State selectedWidthNorm: number = 0.00875;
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
  @State wbConnectedToKernel: boolean = false;
  @State wbCanEdit: boolean = false;
  @State wbCanAdmin: boolean = false;
  @State wbSyncState: number = 0;
  @State wbSequence: number = 0;

  private activeDraft: WhiteboardItemUi | null = null;
  private gestureTarget: WhiteboardEditTarget | null = null;
  private textTarget: WhiteboardEditTarget | null = null;
  private laserPoint: WhiteboardPoint | null = null;
  private toastTimerId: number = -1;
  private readonly erasedIdsInGesture: Set<string> = new Set<string>();

  private pages: Array<WhiteboardPageUi> = [];
  private enteredLandscapeHere: boolean = false;
  private multiTouchActive: boolean = false;
  private pinchInitialized: boolean = false;
  private prevPinchDist: number = 1;
  private prevPinchMidX: number = 0;
  private prevPinchMidY: number = 0;
  private singlePanActive: boolean = false;
  private lastSinglePanX: number = 0;
  private lastSinglePanY: number = 0;
  private touchDownX: number = 0;
  private touchDownY: number = 0;
  private touchMoved: boolean = false;
  private pendingDownNorm: WhiteboardPoint | null = null;
  private pageTabDataSource: CohavoraLazyDataSource<WhiteboardPageTabUi> =
    new CohavoraLazyDataSource<WhiteboardPageTabUi>();
  private canvasSettings: RenderingContextSettings = new RenderingContextSettings(true);
  private ctx: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.canvasSettings);
  private committedCanvas: OffscreenCanvas | null = null;
  private committedCtx: OffscreenCanvasRenderingContext2D | null = null;
  private committedBitmap: ImageBitmap | null = null;
  private committedDirty: boolean = true;
  private committedNeedsFullRebuild: boolean = true;
  private committedW: number = 0;
  private committedH: number = 0;
  private committedCount: number = 0;
  private committedPageId: string = '';
  private committedIsBlackboard: boolean = true;
  private committedSelectedMoveId: string = '';
  private sceneListener: ((scene: WhiteboardScene) => void) | null = null;
  private dragAnchorNorm: WhiteboardPoint | null = null;
  private moveDraft: WhiteboardMoveDraft | null = null;

  aboutToAppear(): void {
    if (this.pages.length === 0) {
      this.pages.push({
        pageId: 'page-1',
        index: 1,
        title: WhiteboardStrings.pageLabel(1),
        width: DEFAULT_PAGE_WIDTH_UNIT,
        height: DEFAULT_PAGE_HEIGHT_UNIT,
        items: [],
        redoItems: []
      });
      this.activePageId = 'page-1';
    }
    if (this.meetingEngine !== null) {
      this.meetingEngine.ensureWhiteboardReady();
      const listener = (scene: WhiteboardScene) => {
        this.mergeEngineScene(scene);
      };
      this.sceneListener = listener;
      this.meetingEngine.addWhiteboardListener(listener);
    }
    this.syncFromEngine();
    this.refreshPageTabs();
  }

  aboutToDisappear(): void {
    this.textTarget = null;
    this.cancelActiveSingleTouchDraft(false);
    if (this.enteredLandscapeHere && this.isLandscape) {
      this.enteredLandscapeHere = false;
      this.onToggleLandscape(false);
    }
    if (this.toastTimerId >= 0) {
      clearTimeout(this.toastTimerId);
      this.toastTimerId = -1;
    }
    this.releaseCommittedLayer();
    if (this.meetingEngine !== null && this.sceneListener !== null) {
      this.meetingEngine.removeWhiteboardListener(this.sceneListener);
    }
    this.sceneListener = null;
  }

  private handleClose(): void {
    if (this.enteredLandscapeHere && this.isLandscape) {
      this.enteredLandscapeHere = false;
      this.onToggleLandscape(false);
    }
    this.onClose();
  }

  private isCompactLandscape(): boolean {
    return this.isLandscape || (this.canvasWidth > this.canvasHeight + 40);
  }

  private releaseCommittedLayer(): void {
    if (this.committedBitmap !== null) {
      try {
        this.committedBitmap.close();
      } catch (err) {
        CohavoraLogger.warn(WB_LOG_TAG, 'releaseCommittedLayer.closeBitmap', err as Object);
      }
      this.committedBitmap = null;
    }
    this.committedCtx = null;
    this.committedCanvas = null;
    this.committedW = 0;
    this.committedH = 0;
    this.committedCount = 0;
    this.committedPageId = '';
    this.committedSelectedMoveId = '';
    this.committedNeedsFullRebuild = true;
    this.committedDirty = true;
  }

  private syncFromEngine(): void {
    if (this.meetingEngine === null) {
      return;
    }
    const scene: WhiteboardScene = this.meetingEngine.getWhiteboardScene();
    this.mergeEngineScene(scene);
  }

  private showToastHint(msg: string): void {
    this.exportStatusToast = msg;
    if (this.toastTimerId >= 0) {
      clearTimeout(this.toastTimerId);
      this.toastTimerId = -1;
    }
    this.toastTimerId = setTimeout(() => {
      this.toastTimerId = -1;
      this.exportStatusToast = '';
    }, 2200);
  }

  private static pointsMatch(a: Array<WhiteboardPoint>, b: Array<WhiteboardPoint>): boolean {
    if (a === b) {
      return true;
    }
    if (a.length !== b.length) {
      return false;
    }
    for (let i = 0; i < a.length; i++) {
      if (Math.abs(a[i].x - b[i].x) > 1e-5 || Math.abs(a[i].y - b[i].y) > 1e-5) {
        return false;
      }
    }
    return true;
  }

  private static strokeMatchesItem(
    existing: WhiteboardItemUi,
    st: WhiteboardStroke,
    uiTool: WhiteboardUiTool,
    pageId: string
  ): boolean {
    return (
      existing.id === st.id &&
      existing.pageId === pageId &&
      existing.tool === uiTool &&
      (existing.colorArgb >>> 0) === (st.colorArgb >>> 0) &&
      Math.abs(existing.widthNormalized - st.widthNormalized) <= 1e-5 &&
      existing.text === (st.text ?? '') &&
      WhiteboardScreen.pointsMatch(existing.points, st.points)
    );
  }

  private mergePageItems(
    prevPage: WhiteboardPageUi | null,
    targetPageId: string,
    strokes: Array<WhiteboardStroke>
  ): Array<WhiteboardItemUi> {
    let existingById: Map<string, WhiteboardItemUi> | null = null;
    if (prevPage !== null && prevPage.items.length > 0) {
      existingById = new Map<string, WhiteboardItemUi>();
      for (let i = 0; i < prevPage.items.length; i++) {
        existingById.set(prevPage.items[i].id, prevPage.items[i]);
      }
    }
    const merged: Array<WhiteboardItemUi> = new Array<WhiteboardItemUi>(strokes.length);
    for (let s = 0; s < strokes.length; s++) {
      const st: WhiteboardStroke = strokes[s];
      const uiTool: WhiteboardUiTool = mapCoreToolToUi(st.tool);
      const existing: WhiteboardItemUi | undefined = existingById !== null ? existingById.get(st.id) : undefined;
      if (existing !== undefined && WhiteboardScreen.strokeMatchesItem(existing, st, uiTool, targetPageId)) {
        merged[s] = existing;
      } else {
        merged[s] = {
          id: st.id,
          pageId: targetPageId,
          authorId: st.authorId,
          tool: uiTool,
          colorArgb: st.colorArgb,
          widthNormalized: st.widthNormalized,
          points: st.points,
          text: st.text ?? '',
          createdAtMs: st.createdAtMs
        };
      }
    }
    return merged;
  }

  private mergeEngineScene(scene: WhiteboardScene): void {
    this.wbConnectedToKernel = scene.connectedToKernel === true;
    this.wbCanEdit = scene.canEdit === true;
    this.wbCanAdmin = scene.canAdmin === true;
    this.wbSyncState = scene.state ?? 0;
    this.wbSequence = scene.revision;
    if (scene.locked !== undefined) {
      this.hostCollabLocked = scene.locked === true;
    }
    if ((this.gestureTarget !== null && !this.isCurrentEdit(this.gestureTarget)) ||
      (this.textTarget !== null && !this.isCurrentEdit(this.textTarget))) {
      this.cancelBoardInput();
    }
    if (scene.pages.length === 0) {
      if (this.committedBitmap === null || this.committedDirty) {
        this.committedNeedsFullRebuild = true;
        this.committedDirty = true;
        this.redrawCanvas();
      }
      return;
    }

    const prevActivePageId: string = this.activePageId;
    const prevActivePage: WhiteboardPageUi | null = this.findPageById(prevActivePageId);
    const prevActiveItems: Array<WhiteboardItemUi> = prevActivePage !== null ? prevActivePage.items : [];
    const prevActiveWidth: number = prevActivePage !== null ? prevActivePage.width : 0;
    const prevActiveHeight: number = prevActivePage !== null ? prevActivePage.height : 0;
    const prevSelectedMoveId: string = this.selectedMoveId;
    let tabsChanged: boolean = false;

    if (this.wbConnectedToKernel) {
      const nextPages: Array<WhiteboardPageUi> = new Array<WhiteboardPageUi>(scene.pages.length);
      if (this.pages.length !== scene.pages.length) {
        tabsChanged = true;
      }
      for (let i = 0; i < scene.pages.length; i++) {
        const enginePage = scene.pages[i];
        const prevPage: WhiteboardPageUi | null = this.findPageById(enginePage.pageId);
        const merged: Array<WhiteboardItemUi> = this.mergePageItems(prevPage, enginePage.pageId, enginePage.strokes);
        const nextIndex: number = i + 1;
        if (
          !tabsChanged &&
          (i >= this.pages.length ||
            this.pages[i].pageId !== enginePage.pageId ||
            this.pages[i].index !== nextIndex)
        ) {
          tabsChanged = true;
        }
        nextPages[i] = {
          pageId: enginePage.pageId,
          index: nextIndex,
          title: WhiteboardStrings.pageLabel(nextIndex),
          width: Math.max(1, enginePage.width ?? DEFAULT_PAGE_WIDTH_UNIT),
          height: Math.max(1, enginePage.height ?? DEFAULT_PAGE_HEIGHT_UNIT),
          items: merged,
          redoItems: []
        };
      }
      this.pages = nextPages;
      const matched: WhiteboardPageUi | null = this.findPageById(scene.activePageId);
      const nextActiveId: string = matched !== null ? matched.pageId : nextPages[0].pageId;
      if (nextActiveId !== prevActivePageId) {
        tabsChanged = true;
      }
      this.activePageId = nextActiveId;
    } else {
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
            width: Math.max(1, enginePage.width ?? DEFAULT_PAGE_WIDTH_UNIT),
            height: Math.max(1, enginePage.height ?? DEFAULT_PAGE_HEIGHT_UNIT),
            items: [],
            redoItems: []
          };
          this.pages.push(targetPage);
          tabsChanged = true;
        } else {
          targetPage.width = Math.max(1, enginePage.width ?? DEFAULT_PAGE_WIDTH_UNIT);
          targetPage.height = Math.max(1, enginePage.height ?? DEFAULT_PAGE_HEIGHT_UNIT);
        }
        targetPage.items = this.mergePageItems(targetPage, targetPage.pageId, enginePage.strokes);
      }
    }

    if (tabsChanged) {
      this.refreshPageTabs();
    }

    const nextActivePage: WhiteboardPageUi = this.activePage();
    if (
      nextActivePage.pageId !== prevActivePageId ||
      nextActivePage.width !== prevActiveWidth ||
      nextActivePage.height !== prevActiveHeight
    ) {
      if (this.wbConnectedToKernel) {
        this.selectedMoveId = '';
      }
      this.committedNeedsFullRebuild = true;
      this.committedDirty = true;
      this.redrawCanvas();
      return;
    }

    const nextItems: Array<WhiteboardItemUi> = nextActivePage.items;
    let prefixMatches: boolean = nextItems.length >= prevActiveItems.length;
    if (prefixMatches) {
      for (let k = 0; k < prevActiveItems.length; k++) {
        if (nextItems[k] !== prevActiveItems[k]) {
          prefixMatches = false;
          break;
        }
      }
    }

    if (prefixMatches && nextItems.length === prevActiveItems.length) {
      // Short-circuit zero-redraw on pure lock / permission / revision changes
      return;
    }

    if (this.wbConnectedToKernel && this.selectedMoveId.length > 0) {
      this.selectedMoveId = '';
    }
    const selectionChanged: boolean = this.selectedMoveId !== prevSelectedMoveId;

    if (
      prefixMatches &&
      nextItems.length > prevActiveItems.length &&
      !selectionChanged &&
      !this.committedNeedsFullRebuild &&
      this.committedBitmap !== null &&
      this.committedPageId === nextActivePage.pageId &&
      this.committedCount === prevActiveItems.length
    ) {
      this.committedDirty = true;
      this.redrawCanvas();
      return;
    }

    this.committedNeedsFullRebuild = true;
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

  private isKernelMode(): boolean {
    return this.meetingEngine !== null;
  }

  private canAdminBoard(): boolean {
    return this.isKernelMode() ? (this.wbConnectedToKernel && this.wbCanAdmin) : this.isHost;
  }

  private canDraw(): boolean {
    if (this.isKernelMode()) {
      return this.wbConnectedToKernel && this.wbCanEdit && this.wbSyncState === 1;
    }
    return this.isHost || !this.hostCollabLocked;
  }

  private syncStatusLabel(): string {
    if (!this.isKernelMode()) {
      return '';
    }
    if (!this.wbConnectedToKernel) {
      return WhiteboardStrings.syncWaitingHost();
    }
    if (this.wbSyncState === 0) {
      return WhiteboardStrings.syncing();
    }
    if (this.wbSyncState === 3) {
      return WhiteboardStrings.hostLeftFrozen();
    }
    if (this.hostCollabLocked) {
      return this.canDraw() ? WhiteboardStrings.hostLockedEditable() : WhiteboardStrings.hostLockOn();
    }
    if (!this.wbCanEdit || this.wbSyncState === 2) {
      return WhiteboardStrings.readOnlyBrowse();
    }
    return WhiteboardStrings.syncedRevision(this.wbSequence);
  }

  private addNewPage(): void {
    if (!this.canAdminBoard()) {
      this.showToastHint(WhiteboardStrings.onlyHostAddPage());
      return;
    }
    this.cancelBoardInput();
    if (this.isKernelMode()) {
      this.meetingEngine!.addWhiteboardPage();
      return;
    }
    const nextIdx: number = this.pages.length + 1;
    const nextId: string = `page-${nextIdx}`;
    this.pages.push({
      pageId: nextId,
      index: nextIdx,
      title: WhiteboardStrings.pageLabel(nextIdx),
      width: DEFAULT_PAGE_WIDTH_UNIT,
      height: DEFAULT_PAGE_HEIGHT_UNIT,
      items: [],
      redoItems: []
    });
    this.activePageId = nextId;
    this.selectedMoveId = '';
    this.refreshPageTabs();
    this.committedNeedsFullRebuild = true;
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private switchPage(pageId: string): void {
    if (pageId !== this.activePageId && (!this.isKernelMode() || this.canAdminBoard())) this.cancelBoardInput();
    if (this.isKernelMode()) {
      if (this.canAdminBoard()) {
        this.meetingEngine!.selectWhiteboardPage(pageId);
      } else if (pageId !== this.activePageId) {
        this.showToastHint(WhiteboardStrings.onlyHostSwitchPage());
      }
      return;
    }
    this.activePageId = pageId;
    this.selectedMoveId = '';
    this.refreshPageTabs();
    this.committedNeedsFullRebuild = true;
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private captureEditTarget(): WhiteboardEditTarget | null {
    if (this.meetingEngine === null) {
      return { roomGeneration: this.roomHandle, boardId: '', pageId: this.activePageId,
        activePageEpoch: 0, interactionEpoch: 0 };
    }
    const target = this.meetingEngine.getWhiteboardEditTarget();
    return target !== null && target.pageId === this.activePageId ? target : null;
  }

  private isCurrentEdit(target: WhiteboardEditTarget): boolean {
    if (!this.canDraw() || target.pageId !== this.activePageId) return false;
    return this.meetingEngine === null ?
      target.boardId === '' && target.roomGeneration === this.roomHandle :
      this.meetingEngine.getWhiteboardEditTarget() === target;
  }

  private commitItem(item: WhiteboardItemUi, target: WhiteboardEditTarget): void {
    if (item.pageId !== target.pageId || !this.isCurrentEdit(target)) {
      return;
    }
    const page: WhiteboardPageUi | null = this.findPageById(target.pageId);
    if (page === null) return;
    page.items.push(item);
    page.redoItems = [];
    const coreTool: WhiteboardTool | null = mapUiToolToCore(item.tool);
    if (this.meetingEngine !== null && coreTool !== null && item.tool !== WhiteboardUiTool.LASER_POINTER) {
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
      this.meetingEngine.addWhiteboardStroke(stroke, target);
    }
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private performUndo(): void {
    if (!this.canDraw()) {
      return;
    }
    if (this.isKernelMode()) {
      this.meetingEngine!.undoWhiteboard();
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
    this.committedNeedsFullRebuild = true;
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private performRedo(): void {
    if (!this.canDraw()) {
      return;
    }
    if (this.isKernelMode()) {
      this.meetingEngine!.redoWhiteboard();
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
    this.committedNeedsFullRebuild = true;
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private performClear(): void {
    if (!this.canAdminBoard()) {
      this.showToastHint(WhiteboardStrings.onlyHostClearPage());
      return;
    }
    if (this.isKernelMode()) {
      this.meetingEngine!.clearWhiteboard();
      return;
    }
    const page: WhiteboardPageUi = this.activePage();
    page.items = [];
    page.redoItems = [];
    this.selectedMoveId = '';
    this.committedNeedsFullRebuild = true;
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private toggleHostLock(): void {
    if (!this.canAdminBoard()) {
      return;
    }
    const nextLocked: boolean = !this.hostCollabLocked;
    if (this.isKernelMode()) {
      this.meetingEngine!.setWhiteboardLocked(nextLocked);
      return;
    }
    this.hostCollabLocked = nextLocked;
  }

  private toggleThemeBoard(): void {
    this.isBlackboard = !this.isBlackboard;
    this.committedNeedsFullRebuild = true;
    this.committedDirty = true;
    this.redrawCanvas();
  }

  private activePageSizeUnits(): WhiteboardSizeVp {
    const page: WhiteboardPageUi = this.activePage();
    return {
      width: Math.max(1, page.width),
      height: Math.max(1, page.height)
    };
  }

  private stagePadVp(): number {
    return this.isCompactLandscape() ? 6 : 10;
  }

  private computeBasePageSize(): WhiteboardSizeVp {
    const pad: number = this.stagePadVp();
    const availW: number = Math.max(1, this.canvasWidth - pad * 2);
    const availH: number = Math.max(1, this.canvasHeight - pad * 2);
    const pSize: WhiteboardSizeVp = this.activePageSizeUnits();
    const fit: number = Math.min(availW / pSize.width, availH / pSize.height);
    return {
      width: pSize.width * fit,
      height: pSize.height * fit
    };
  }

  private computeMaxPan(scale: number): PanBounds {
    const pad: number = this.stagePadVp();
    const base: WhiteboardSizeVp = this.computeBasePageSize();
    const safeScale: number = Math.max(MIN_VIEWPORT_SCALE, scale);
    const scaledW: number = base.width * safeScale;
    const scaledH: number = base.height * safeScale;
    return {
      maxX: Math.max(0, (scaledW - this.canvasWidth) * 0.5 + pad),
      maxY: Math.max(0, (scaledH - this.canvasHeight) * 0.5 + pad)
    };
  }

  private computePageRect(): WhiteboardPageRect {
    const safeScale: number = Math.min(MAX_VIEWPORT_SCALE, Math.max(MIN_VIEWPORT_SCALE, this.viewportScale));
    const base: WhiteboardSizeVp = this.computeBasePageSize();
    const scaledW: number = base.width * safeScale;
    const scaledH: number = base.height * safeScale;
    const bounds: PanBounds = this.computeMaxPan(safeScale);
    const clampedX: number = Math.min(bounds.maxX, Math.max(-bounds.maxX, this.viewportOffsetX));
    const clampedY: number = Math.min(bounds.maxY, Math.max(-bounds.maxY, this.viewportOffsetY));
    return {
      left: (this.canvasWidth - scaledW) * 0.5 + clampedX,
      top: (this.canvasHeight - scaledH) * 0.5 + clampedY,
      width: scaledW,
      height: scaledH
    };
  }

  private applyFocalZoomAndPan(zoomFactor: number, dx: number, dy: number, fx: number, fy: number): void {
    const s0: number = Math.min(MAX_VIEWPORT_SCALE, Math.max(MIN_VIEWPORT_SCALE, this.viewportScale));
    const s1: number = Math.min(MAX_VIEWPORT_SCALE, Math.max(MIN_VIEWPORT_SCALE, s0 * zoomFactor));
    if (s1 <= 1.01) {
      this.viewportScale = MIN_VIEWPORT_SCALE;
      this.viewportOffsetX = 0;
      this.viewportOffsetY = 0;
      return;
    }
    const ratio: number = s1 / s0;
    const halfW: number = this.canvasWidth * 0.5;
    const halfH: number = this.canvasHeight * 0.5;
    const rawOx: number = (this.viewportOffsetX + halfW - fx) * ratio + fx - halfW + dx;
    const rawOy: number = (this.viewportOffsetY + halfH - fy) * ratio + fy - halfH + dy;
    const bounds: PanBounds = this.computeMaxPan(s1);
    this.viewportScale = s1;
    this.viewportOffsetX = Math.min(bounds.maxX, Math.max(-bounds.maxX, rawOx));
    this.viewportOffsetY = Math.min(bounds.maxY, Math.max(-bounds.maxY, rawOy));
  }

  private computeOffscreenPageSize(): WhiteboardSizeVp {
    const pSize: WhiteboardSizeVp = this.activePageSizeUnits();
    const scale: number = Math.min(MAX_OFFSCREEN_PAGE_DIM / pSize.width, MAX_OFFSCREEN_PAGE_DIM / pSize.height);
    return {
      width: Math.max(64, Math.round(pSize.width * scale)),
      height: Math.max(64, Math.round(pSize.height * scale))
    };
  }

  private distancePointToSegment(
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
    if (lenSq <= 0.0001) {
      return Math.hypot(px - ax, py - ay);
    }
    const t: number = Math.min(1, Math.max(0, ((px - ax) * dx + (py - ay) * dy) / lenSq));
    return Math.hypot(px - (ax + t * dx), py - (ay + t * dy));
  }

  private findItemNear(nx: number, ny: number): WhiteboardItemUi | null {
    const page: WhiteboardPageUi = this.activePage();
    const pr: WhiteboardPageRect = this.computePageRect();
    const px: number = nx * pr.width;
    const py: number = ny * pr.height;
    const tol: number = 18;
    for (let i = page.items.length - 1; i >= 0; i--) {
      const item = page.items[i];
      if (item.points.length === 0) {
        continue;
      }
      if (item.tool === WhiteboardUiTool.TEXT || item.points.length === 1) {
        const pt: WhiteboardPoint = item.points[0];
        if (Math.hypot(pt.x * pr.width - px, pt.y * pr.height - py) <= tol * 1.8) {
          return item;
        }
        continue;
      }
      if (
        item.tool === WhiteboardUiTool.RECTANGLE ||
        item.tool === WhiteboardUiTool.ELLIPSE
      ) {
        const first: WhiteboardPoint = item.points[0];
        const last: WhiteboardPoint = item.points[item.points.length - 1];
        const minX: number = Math.min(first.x, last.x) * pr.width - tol;
        const maxX: number = Math.max(first.x, last.x) * pr.width + tol;
        const minY: number = Math.min(first.y, last.y) * pr.height - tol;
        const maxY: number = Math.max(first.y, last.y) * pr.height + tol;
        if (px >= minX && px <= maxX && py >= minY && py <= maxY) {
          return item;
        }
        continue;
      }
      for (let p = 0; p < item.points.length - 1; p++) {
        const a: WhiteboardPoint = item.points[p];
        const b: WhiteboardPoint = item.points[p + 1];
        if (
          this.distancePointToSegment(
            px,
            py,
            a.x * pr.width,
            a.y * pr.height,
            b.x * pr.width,
            b.y * pr.height
          ) <= tol
        ) {
          return item;
        }
      }
    }
    return null;
  }

  private eraseNear(nx: number, ny: number, target: WhiteboardEditTarget): void {
    if (!this.isCurrentEdit(target)) return;
    const hit: WhiteboardItemUi | null = this.findItemNear(nx, ny);
    if (hit === null || hit.pageId !== target.pageId || this.erasedIdsInGesture.has(hit.id)) {
      return;
    }
    this.erasedIdsInGesture.add(hit.id);
    if (this.isKernelMode()) {
      this.meetingEngine!.eraseWhiteboardObject(hit.id, target);
      if (!this.isCurrentEdit(target)) return;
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
    this.committedNeedsFullRebuild = true;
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
        if (!this.moveDraft) this.moveDraft = { item, originalPoints: item.points };
        if (this.moveDraft.item !== item) return;
        const movedPoints: Array<WhiteboardPoint> = new Array<WhiteboardPoint>(item.points.length);
        for (let p = 0; p < item.points.length; p++) {
          const srcPt: WhiteboardPoint = item.points[p];
          movedPoints[p] = {
            x: Math.min(1, Math.max(0, srcPt.x + dx)),
            y: Math.min(1, Math.max(0, srcPt.y + dy)),
            pressure: srcPt.pressure
          };
        }
        item.points = movedPoints;
        break;
      }
    }
  }

  private toNormPoint(touchX: number, touchY: number, clamp: boolean): WhiteboardPoint | null {
    const pr: WhiteboardPageRect = this.computePageRect();
    if (pr.width <= 1 || pr.height <= 1) {
      return null;
    }
    const rawX: number = (touchX - pr.left) / pr.width;
    const rawY: number = (touchY - pr.top) / pr.height;
    if (!clamp && (rawX < 0 || rawX > 1 || rawY < 0 || rawY > 1)) {
      return null;
    }
    return {
      x: Math.min(1, Math.max(0, rawX)),
      y: Math.min(1, Math.max(0, rawY)),
      pressure: 1.0
    };
  }

  private dismissTextPrompt(): void {
    this.textTarget = null;
    this.showTextPrompt = false;
    this.pendingTextValue = '';
  }

  private submitPendingText(): void {
    const target = this.textTarget;
    const trimmed: string = this.pendingTextValue.trim();
    this.dismissTextPrompt();
    if (target === null || trimmed.length === 0 || !this.isCurrentEdit(target)) return;
    this.commitItem({
      id: `wb_txt_${Date.now()}`,
      pageId: target.pageId,
      authorId: this.localIdentity,
      tool: WhiteboardUiTool.TEXT,
      colorArgb: this.selectedColorArgb,
      widthNormalized: this.selectedWidthNorm,
      points: [this.pendingTextPoint],
      text: trimmed,
      createdAtMs: Date.now()
    }, target);
  }

  private cancelBoardInput(): void {
    this.dismissTextPrompt();
    this.cancelActiveSingleTouchDraft();
  }

  private cancelActiveSingleTouchDraft(redraw: boolean = true): void {
    const hadTransient: boolean = this.activeDraft !== null || this.laserPoint !== null || this.moveDraft !== null;
    this.gestureTarget = null;
    if (this.moveDraft) {
      this.moveDraft.item.points = this.moveDraft.originalPoints;
      this.moveDraft = null;
      this.committedNeedsFullRebuild = true;
      this.committedDirty = true;
    }
    this.erasedIdsInGesture.clear();
    this.activeDraft = null;
    this.laserPoint = null;
    this.dragAnchorNorm = null;
    this.singlePanActive = false;
    this.pendingDownNorm = null;
    if (hadTransient && redraw) {
      this.redrawCanvas();
    }
  }

  private handleCanvasTouch(event: TouchEvent): void {
    const activeTouches: Array<TouchObject> = [];
    for (let i = 0; i < event.touches.length; i++) {
      const t: TouchObject = event.touches[i];
      if (t.type !== TouchType.Up && t.type !== TouchType.Cancel) {
        activeTouches.push(t);
      }
    }

    // Two-finger pinch zoom & pan works anytime across all tools (including read-only/locked)
    if (activeTouches.length >= 2) {
      if (!this.multiTouchActive) {
        this.multiTouchActive = true;
        this.cancelActiveSingleTouchDraft();
      }
      const t0: TouchObject = activeTouches[0];
      const t1: TouchObject = activeTouches[1];
      const dist: number = Math.max(1, Math.hypot(t1.x - t0.x, t1.y - t0.y));
      const midX: number = (t0.x + t1.x) * 0.5;
      const midY: number = (t0.y + t1.y) * 0.5;
      if (!this.pinchInitialized) {
        this.prevPinchDist = dist;
        this.prevPinchMidX = midX;
        this.prevPinchMidY = midY;
        this.pinchInitialized = true;
      } else {
        const zoomFactor: number = dist / Math.max(1, this.prevPinchDist);
        const dx: number = midX - this.prevPinchMidX;
        const dy: number = midY - this.prevPinchMidY;
        this.prevPinchDist = dist;
        this.prevPinchMidX = midX;
        this.prevPinchMidY = midY;
        this.applyFocalZoomAndPan(zoomFactor, dx, dy, midX, midY);
        this.redrawCanvas();
      }
      return;
    }

    if (activeTouches.length === 1 && this.multiTouchActive) {
      this.pinchInitialized = false;
      return;
    }

    if (activeTouches.length === 0) {
      if (this.multiTouchActive) {
        this.multiTouchActive = false;
        this.pinchInitialized = false;
        this.singlePanActive = false;
        this.erasedIdsInGesture.clear();
        return;
      }
      this.erasedIdsInGesture.clear();
      this.singlePanActive = false;
      const target = this.gestureTarget;
      this.gestureTarget = null;
      if (event.type === TouchType.Cancel || target === null || !this.isCurrentEdit(target)) {
        this.cancelActiveSingleTouchDraft();
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.TEXT) {
        if (!this.touchMoved && this.pendingDownNorm !== null && this.canDraw()) {
          this.textTarget = target;
          this.pendingTextPoint = this.pendingDownNorm;
          this.pendingTextValue = '';
          this.showTextPrompt = true;
        }
        this.pendingDownNorm = null;
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.ERASER) {
        if (!this.touchMoved && this.pendingDownNorm !== null && this.canDraw()) {
          this.eraseNear(this.pendingDownNorm.x, this.pendingDownNorm.y, target);
        }
        this.pendingDownNorm = null;
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.LASER_POINTER) {
        this.laserPoint = null;
        this.pendingDownNorm = null;
        this.redrawCanvas();
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.SELECT_MOVE) {
        const draft = this.moveDraft;
        this.moveDraft = null;
        if (draft && this.isKernelMode()) {
          const movedItem = draft.item;
          if (movedItem.id === this.selectedMoveId && movedItem.pageId === target.pageId &&
            this.activePage().items.includes(movedItem)) {
            const coreTool: WhiteboardTool | null = mapUiToolToCore(movedItem.tool);
            if (coreTool !== null && movedItem.tool !== WhiteboardUiTool.LASER_POINTER) {
              const oldId: string = movedItem.id;
              const newId: string = `wb_${Date.now()}_${Math.floor(Math.random() * 10000)}`;
              movedItem.id = newId;
              movedItem.createdAtMs = Date.now();
              this.selectedMoveId = newId;
              this.meetingEngine!.eraseWhiteboardObject(oldId, target);
              const syncedStroke: WhiteboardStroke = {
                id: newId,
                authorId: movedItem.authorId,
                tool: coreTool,
                colorArgb: movedItem.colorArgb,
                widthNormalized: movedItem.widthNormalized,
                points: copyPoints(movedItem.points),
                createdAtMs: movedItem.createdAtMs,
                text: movedItem.text
              };
              this.meetingEngine!.addWhiteboardStroke(syncedStroke, target);
            }
          }
        }
        this.dragAnchorNorm = null;
        this.pendingDownNorm = null;
        return;
      }
      this.pendingDownNorm = null;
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
        this.commitItem(finished, target);
      }
      return;
    }

    // Single active finger
    const t0: TouchObject = activeTouches[0];
    if (this.selectedTool === WhiteboardUiTool.PAN) {
      if (event.type === TouchType.Down) {
        this.singlePanActive = true;
        this.lastSinglePanX = t0.x;
        this.lastSinglePanY = t0.y;
      } else if (event.type === TouchType.Move && this.singlePanActive) {
        const dx: number = t0.x - this.lastSinglePanX;
        const dy: number = t0.y - this.lastSinglePanY;
        this.lastSinglePanX = t0.x;
        this.lastSinglePanY = t0.y;
        this.applyFocalZoomAndPan(1.0, dx, dy, t0.x, t0.y);
        this.redrawCanvas();
      }
      return;
    }

    if (!this.canDraw()) {
      return;
    }

    if (event.type === TouchType.Down) {
      this.touchDownX = t0.x;
      this.touchDownY = t0.y;
      this.touchMoved = false;
      this.erasedIdsInGesture.clear();
      const normPt: WhiteboardPoint | null = this.toNormPoint(t0.x, t0.y, false);
      this.gestureTarget = normPt === null ? null : this.captureEditTarget();
      this.pendingDownNorm = normPt;
      if (normPt === null || this.gestureTarget === null) {
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.TEXT || this.selectedTool === WhiteboardUiTool.ERASER) {
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.SELECT_MOVE) {
        const hit: WhiteboardItemUi | null = this.findItemNear(normPt.x, normPt.y);
        const nextMoveId: string = hit !== null ? hit.id : '';
        this.dragAnchorNorm = normPt;
        if (nextMoveId !== this.selectedMoveId) {
          this.selectedMoveId = nextMoveId;
          this.committedNeedsFullRebuild = true;
          this.committedDirty = true;
          this.redrawCanvas();
        }
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.LASER_POINTER) {
        this.laserPoint = normPt;
        this.redrawCanvas();
        return;
      }
      this.activeDraft = {
        id: `wb_${Date.now()}_${Math.floor(Math.random() * 10000)}`,
        pageId: this.gestureTarget.pageId,
        authorId: this.localIdentity,
        tool: this.selectedTool,
        colorArgb: this.selectedColorArgb,
        widthNormalized: this.selectedWidthNorm,
        points: [normPt],
        text: '',
        createdAtMs: Date.now()
      };
      this.redrawCanvas();
    } else if (event.type === TouchType.Move) {
      const target = this.gestureTarget;
      if (target === null || !this.isCurrentEdit(target)) {
        this.cancelActiveSingleTouchDraft();
        return;
      }
      if (!this.touchMoved && Math.hypot(t0.x - this.touchDownX, t0.y - this.touchDownY) > 6) {
        this.touchMoved = true;
      }
      if (this.selectedTool === WhiteboardUiTool.ERASER) {
        if (this.touchMoved) {
          const erasePt: WhiteboardPoint | null = this.toNormPoint(t0.x, t0.y, false);
          if (erasePt !== null) {
            this.eraseNear(erasePt.x, erasePt.y, target);
          }
        }
        return;
      }
      const pt: WhiteboardPoint | null = this.toNormPoint(t0.x, t0.y, true);
      if (pt === null) {
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.SELECT_MOVE && this.dragAnchorNorm !== null) {
        const dx: number = pt.x - this.dragAnchorNorm.x;
        const dy: number = pt.y - this.dragAnchorNorm.y;
        this.dragAnchorNorm = pt;
        if (this.selectedMoveId.length > 0 && (dx !== 0 || dy !== 0)) {
          this.translateSelectedItem(dx, dy);
          this.committedNeedsFullRebuild = true;
          this.committedDirty = true;
          this.redrawCanvas();
        }
        return;
      }
      if (this.selectedTool === WhiteboardUiTool.LASER_POINTER && this.pendingDownNorm !== null) {
        this.laserPoint = pt;
        this.redrawCanvas();
        return;
      }
      if (this.activeDraft !== null) {
        const pr: WhiteboardPageRect = this.computePageRect();
        const isFreehand: boolean =
          this.activeDraft.tool === WhiteboardUiTool.PEN ||
          this.activeDraft.tool === WhiteboardUiTool.HIGHLIGHTER;
        if (isFreehand) {
          if (this.activeDraft.points.length > 0) {
            const lastPt: WhiteboardPoint = this.activeDraft.points[this.activeDraft.points.length - 1];
            const distVp: number = Math.hypot(
              (pt.x - lastPt.x) * pr.width,
              (pt.y - lastPt.y) * pr.height
            );
            if (distVp < 1.5) {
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
    }
  }

  private resolveRenderColorArgb(colorArgb: number): number {
    const rgb: number = colorArgb & 0x00FFFFFF;
    const r: number = (rgb >> 16) & 0xFF;
    const g: number = (rgb >> 8) & 0xFF;
    const b: number = rgb & 0xFF;
    const luma: number = 0.299 * r + 0.587 * g + 0.114 * b;
    if (this.isBlackboard && luma < 60) {
      return 0xFFF8FAFC;
    }
    if (!this.isBlackboard && luma > 235) {
      return 0xFF1F2329;
    }
    return ((0xFF000000 | rgb) >>> 0);
  }

  private drawPageGrid(targetCtx: CanvasRenderer, ox: number, oy: number, w: number, h: number): void {
    targetCtx.save();
    targetCtx.strokeStyle = this.isBlackboard ? 'rgba(255,255,255,0.06)' : 'rgba(15,23,42,0.06)';
    targetCtx.lineWidth = 1;
    targetCtx.beginPath();
    const step: number = Math.max(18, Math.round(w / 24));
    for (let x = ox + step; x < ox + w; x += step) {
      targetCtx.moveTo(x, oy);
      targetCtx.lineTo(x, oy + h);
    }
    for (let y = oy + step; y < oy + h; y += step) {
      targetCtx.moveTo(ox, y);
      targetCtx.lineTo(ox + w, y);
    }
    targetCtx.stroke();
    targetCtx.restore();
  }

  private drawItem(targetCtx: CanvasRenderer, item: WhiteboardItemUi, ox: number, oy: number, rw: number, rh: number): void {
    if (item.points.length === 0 || rw <= 1 || rh <= 1) {
      return;
    }
    const pageScale: number = Math.max(0.35, Math.min(rw, rh) / 360.0);
    const desktopWidth: number = Math.min(64.0, Math.max(1.0, item.widthNormalized * 400.0));
    const strokeWidthPx: number = Math.max(1.2, desktopWidth * pageScale);
    const renderArgb: number = this.resolveRenderColorArgb(item.colorArgb);
    targetCtx.save();
    targetCtx.lineCap = 'round';
    targetCtx.lineJoin = 'round';
    targetCtx.globalAlpha = 1.0;

    if (item.tool === WhiteboardUiTool.TEXT) {
      const pt = item.points[0];
      const px: number = ox + pt.x * rw;
      const py: number = oy + pt.y * rh;
      const fontSize: number = Math.max(8, Math.round(22 * pageScale));
      targetCtx.font = `600 ${fontSize}px sans-serif`;
      targetCtx.fillStyle = argbIntToCssRgba(renderArgb);
      targetCtx.fillText(item.text, px, py);
      if (item.id === this.selectedMoveId) {
        targetCtx.strokeStyle = '#FF2DD4BF';
        targetCtx.lineWidth = 1.5;
        targetCtx.setLineDash([5, 4]);
        targetCtx.strokeRect(
          px - 6,
          py - fontSize,
          Math.max(60, item.text.length * fontSize * 0.65),
          fontSize + 10
        );
      }
      targetCtx.restore();
      return;
    }

    if (item.tool === WhiteboardUiTool.HIGHLIGHTER) {
      targetCtx.strokeStyle = argbIntToCssRgba(renderArgb, 0.35);
      targetCtx.lineWidth = strokeWidthPx * 3.2;
    } else if (item.tool === WhiteboardUiTool.ERASER) {
      targetCtx.strokeStyle = this.isBlackboard ? '#FF101722' : '#FFFDFDFD';
      targetCtx.lineWidth = strokeWidthPx * 3.0;
    } else {
      targetCtx.strokeStyle = argbIntToCssRgba(renderArgb);
      targetCtx.lineWidth = strokeWidthPx;
    }

    const first = item.points[0];
    const last = item.points[item.points.length - 1];

    if (item.tool === WhiteboardUiTool.RECTANGLE) {
      const left: number = ox + Math.min(first.x, last.x) * rw;
      const top: number = oy + Math.min(first.y, last.y) * rh;
      const rectW: number = Math.abs(last.x - first.x) * rw;
      const rectH: number = Math.abs(last.y - first.y) * rh;
      targetCtx.strokeRect(left, top, rectW, rectH);
    } else if (item.tool === WhiteboardUiTool.ELLIPSE) {
      const cx: number = ox + ((first.x + last.x) * 0.5) * rw;
      const cy: number = oy + ((first.y + last.y) * 0.5) * rh;
      const rx: number = Math.max(1, Math.abs(last.x - first.x) * 0.5 * rw);
      const ry: number = Math.max(1, Math.abs(last.y - first.y) * 0.5 * rh);
      targetCtx.beginPath();
      targetCtx.ellipse(cx, cy, rx, ry, 0, 0, Math.PI * 2);
      targetCtx.stroke();
    } else if (item.tool === WhiteboardUiTool.LINE) {
      targetCtx.beginPath();
      targetCtx.moveTo(ox + first.x * rw, oy + first.y * rh);
      targetCtx.lineTo(ox + last.x * rw, oy + last.y * rh);
      targetCtx.stroke();
    } else if (item.tool === WhiteboardUiTool.ARROW) {
      const x1: number = ox + first.x * rw;
      const y1: number = oy + first.y * rh;
      const x2: number = ox + last.x * rw;
      const y2: number = oy + last.y * rh;
      targetCtx.beginPath();
      targetCtx.moveTo(x1, y1);
      targetCtx.lineTo(x2, y2);
      targetCtx.stroke();
      const angle: number = Math.atan2(y2 - y1, x2 - x1);
      const headLen: number = Math.max(6, 12 * pageScale);
      targetCtx.beginPath();
      targetCtx.moveTo(x2, y2);
      targetCtx.lineTo(x2 - headLen * Math.cos(angle - Math.PI / 6), y2 - headLen * Math.sin(angle - Math.PI / 6));
      targetCtx.moveTo(x2, y2);
      targetCtx.lineTo(x2 - headLen * Math.cos(angle + Math.PI / 6), y2 - headLen * Math.sin(angle + Math.PI / 6));
      targetCtx.stroke();
    } else {
      targetCtx.beginPath();
      targetCtx.moveTo(ox + first.x * rw, oy + first.y * rh);
      for (let i = 1; i < item.points.length; i++) {
        targetCtx.lineTo(ox + item.points[i].x * rw, oy + item.points[i].y * rh);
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
        ox + minX * rw - 8,
        oy + minY * rh - 8,
        Math.max(24, (maxX - minX) * rw + 16),
        Math.max(24, (maxY - minY) * rh + 16)
      );
    }
    targetCtx.restore();
  }

  private renderPageIntoContext(targetCtx: CanvasRenderer, w: number, h: number): void {
    targetCtx.clearRect(0, 0, w, h);
    targetCtx.fillStyle = this.isBlackboard ? '#FF101722' : '#FFFDFDFD';
    targetCtx.fillRect(0, 0, w, h);
    this.drawPageGrid(targetCtx, 0, 0, w, h);
    const page: WhiteboardPageUi = this.activePage();
    for (let i = 0; i < page.items.length; i++) {
      this.drawItem(targetCtx, page.items[i], 0, 0, w, h);
    }
  }

  private rebuildCommittedLayer(offW: number, offH: number): void {
    if (offW <= 1 || offH <= 1) {
      return;
    }
    const page: WhiteboardPageUi = this.activePage();
    const canIncremental: boolean =
      !this.committedNeedsFullRebuild &&
      this.committedBitmap !== null &&
      this.committedCanvas !== null &&
      this.committedCtx !== null &&
      this.committedW === offW &&
      this.committedH === offH &&
      this.committedPageId === page.pageId &&
      this.committedIsBlackboard === this.isBlackboard &&
      this.committedSelectedMoveId === this.selectedMoveId &&
      this.committedCount >= 0 &&
      this.committedCount <= page.items.length;

    if (canIncremental && page.items.length === this.committedCount) {
      this.committedDirty = false;
      return;
    }

    if (
      this.committedCanvas === null ||
      this.committedCtx === null ||
      this.committedW !== offW ||
      this.committedH !== offH
    ) {
      this.committedCanvas = new OffscreenCanvas(offW, offH);
      this.committedCtx = this.committedCanvas.getContext('2d', this.canvasSettings);
      this.committedW = offW;
      this.committedH = offH;
    }
    const offCtx: OffscreenCanvasRenderingContext2D | null = this.committedCtx;
    if (offCtx === null) {
      return;
    }

    if (canIncremental && this.committedBitmap !== null && page.items.length > this.committedCount) {
      offCtx.clearRect(0, 0, offW, offH);
      offCtx.drawImage(this.committedBitmap, 0, 0, offW, offH);
      for (let i = this.committedCount; i < page.items.length; i++) {
        this.drawItem(offCtx, page.items[i], 0, 0, offW, offH);
      }
    } else {
      this.renderPageIntoContext(offCtx, offW, offH);
    }

    const nextBitmap: ImageBitmap = this.committedCanvas.transferToImageBitmap();
    const oldBitmap: ImageBitmap | null = this.committedBitmap;
    this.committedBitmap = nextBitmap;
    if (oldBitmap !== null) {
      try {
        oldBitmap.close();
      } catch (err) {
        CohavoraLogger.warn(WB_LOG_TAG, 'rebuildCommittedLayer.closeBitmap', err as Object);
      }
    }
    this.committedCount = page.items.length;
    this.committedPageId = page.pageId;
    this.committedIsBlackboard = this.isBlackboard;
    this.committedSelectedMoveId = this.selectedMoveId;
    this.committedNeedsFullRebuild = false;
    this.committedDirty = false;
  }

  private redrawCanvas(): void {
    const w: number = this.canvasWidth;
    const h: number = this.canvasHeight;
    if (w <= 1 || h <= 1) {
      return;
    }
    const offSize: WhiteboardSizeVp = this.computeOffscreenPageSize();
    const activePageIdNow: string = this.activePage().pageId;
    if (
      this.committedDirty ||
      this.committedBitmap === null ||
      this.committedW !== offSize.width ||
      this.committedH !== offSize.height ||
      this.committedPageId !== activePageIdNow ||
      this.committedIsBlackboard !== this.isBlackboard ||
      this.committedSelectedMoveId !== this.selectedMoveId
    ) {
      this.rebuildCommittedLayer(offSize.width, offSize.height);
    }

    this.ctx.clearRect(0, 0, w, h);
    this.ctx.fillStyle = this.isBlackboard ? '#FF070B12' : paletteForMode(this.themeMode).surfaceAlt;
    this.ctx.fillRect(0, 0, w, h);

    const pr: WhiteboardPageRect = this.computePageRect();
    if (pr.width > 1 && pr.height > 1) {
      if (this.committedBitmap !== null) {
        this.ctx.drawImage(this.committedBitmap, pr.left, pr.top, pr.width, pr.height);
      }

      if (this.activeDraft !== null || this.laserPoint !== null) {
        this.ctx.save();
        this.ctx.beginPath();
        this.ctx.rect(pr.left, pr.top, pr.width, pr.height);
        this.ctx.clip();
        if (this.activeDraft !== null) {
          this.drawItem(this.ctx, this.activeDraft, pr.left, pr.top, pr.width, pr.height);
        }
        if (this.laserPoint !== null) {
          const lx: number = pr.left + this.laserPoint.x * pr.width;
          const ly: number = pr.top + this.laserPoint.y * pr.height;
          this.ctx.fillStyle = 'rgba(239, 68, 68, 0.28)';
          this.ctx.beginPath();
          this.ctx.arc(lx, ly, 14, 0, Math.PI * 2);
          this.ctx.fill();
          this.ctx.fillStyle = '#FFEF4444';
          this.ctx.beginPath();
          this.ctx.arc(lx, ly, 5, 0, Math.PI * 2);
          this.ctx.fill();
        }
        this.ctx.restore();
      }

      this.ctx.save();
      this.ctx.strokeStyle = this.isBlackboard ? '#FF2B3B52' : '#FFCBD5E1';
      this.ctx.lineWidth = 1.2;
      this.ctx.strokeRect(pr.left, pr.top, pr.width, pr.height);
      this.ctx.restore();
    }
  }

  private resetViewportTransform(): void {
    this.viewportScale = MIN_VIEWPORT_SCALE;
    this.viewportOffsetX = 0;
    this.viewportOffsetY = 0;
    this.redrawCanvas();
  }

  private async exportWhiteboardPng(): Promise<void> {
    let pm: image.PixelMap | null = null;
    let packer: image.ImagePacker | null = null;
    try {
      const uiCtx: UIContext = this.getUIContext();
      const ctx = uiCtx.getHostContext() as common.UIAbilityContext;
      const expSize: WhiteboardSizeVp = this.computeOffscreenPageSize();
      try {
        const expCanvas = new OffscreenCanvas(expSize.width, expSize.height);
        const expCtx: OffscreenCanvasRenderingContext2D = expCanvas.getContext('2d', this.canvasSettings);
        this.renderPageIntoContext(expCtx, expSize.width, expSize.height);
        pm = expCtx.getPixelMap(0, 0, expSize.width, expSize.height);
      } catch (offErr) {
        CohavoraLogger.warn(WB_LOG_TAG, 'exportWhiteboardPng.offscreenFallback', offErr as Object);
        pm = await uiCtx.getComponentSnapshot().get('cohavora_whiteboard_canvas');
      }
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
        this.showToastHint(WhiteboardStrings.exportPngSaved());
      }
    } catch (err) {
      CohavoraLogger.error(WB_LOG_TAG, 'exportWhiteboardPng', err as Object);
    } finally {
      if (packer !== null) {
        try {
          await packer.release();
        } catch (pErr) {
          CohavoraLogger.warn(WB_LOG_TAG, 'exportWhiteboardPng.releasePacker', pErr as Object);
        }
      }
      if (pm !== null) {
        try {
          await pm.release();
        } catch (mErr) {
          CohavoraLogger.warn(WB_LOG_TAG, 'exportWhiteboardPng.releasePixelMap', mErr as Object);
        }
      }
    }
  }

  private static a11yKeyForTool(tool: WhiteboardUiTool): string {
    switch (tool) {
      case WhiteboardUiTool.PEN:
        return 'a11y_wb_tool_pen';
      case WhiteboardUiTool.HIGHLIGHTER:
        return 'a11y_wb_tool_highlighter';
      case WhiteboardUiTool.LASER_POINTER:
        return 'a11y_wb_tool_laser';
      case WhiteboardUiTool.LINE:
        return 'a11y_wb_tool_line';
      case WhiteboardUiTool.ARROW:
        return 'a11y_wb_tool_arrow';
      case WhiteboardUiTool.RECTANGLE:
        return 'a11y_wb_tool_rect';
      case WhiteboardUiTool.ELLIPSE:
        return 'a11y_wb_tool_ellipse';
      case WhiteboardUiTool.TEXT:
        return 'a11y_wb_tool_text';
      case WhiteboardUiTool.ERASER:
        return 'a11y_wb_tool_eraser';
      case WhiteboardUiTool.SELECT_MOVE:
        return 'a11y_wb_tool_select';
      case WhiteboardUiTool.PAN:
        return 'a11y_wb_tool_pan';
      default:
        return 'a11y_wb_tool_pen';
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
      .accessibilityText(AppStrings.get(WhiteboardScreen.a11yKeyForTool(tool)))
      .onClick(() => {
        if (this.selectedTool !== tool) this.cancelActiveSingleTouchDraft();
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
        .accessibilityLevel('no')
    }
    .width(30)
    .height(30)
    .accessibilityText(hexCss)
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
        .accessibilityLevel('no')
    }
    .width(30)
    .height(30)
    .borderRadius(15)
    .backgroundColor(
      Math.abs(this.selectedWidthNorm - widthNorm) < 0.0005
        ? paletteForMode(this.themeMode).accentSoft
        : paletteForMode(this.themeMode).surfaceAlt
    )
    .accessibilityText(`${dotSize}px`)
    .onClick(() => {
      this.selectedWidthNorm = widthNorm;
    })
  }

  private activePageDisplayIndex(): number {
    for (let i = 0; i < this.pages.length; i++) {
      if (this.pages[i].pageId === this.activePageId) {
        return i;
      }
    }
    return 0;
  }

  private stepPageBy(delta: number): void {
    if (this.pages.length === 0) {
      return;
    }
    const idx: number = this.activePageDisplayIndex();
    const nextIdx: number = (idx + delta + this.pages.length) % this.pages.length;
    this.switchPage(this.pages[nextIdx].pageId);
  }

  build() {
    Column({ space: this.isCompactLandscape() ? 6 : 8 }) {
      // Top navigation & whiteboard actions
      Row({ space: 6 }) {
        CohavoraOutlineButton({
          label: WhiteboardStrings.back(),
          btnHeight: this.isCompactLandscape() ? 30 : 32,
          onAction: () => {
            this.handleClose();
          }
        })
        .width(56)
        .id('cohavora_whiteboard_back_btn')

        Column() {
          Text(WhiteboardStrings.title())
            .fontSize(this.isCompactLandscape() ? 14 : 15)
            .fontWeight(FontWeight.Bold)
            .fontColor(paletteForMode(this.themeMode).text)
            .maxLines(1)
          if (!this.isCompactLandscape() && this.isKernelMode()) {
            Text(this.syncStatusLabel())
              .fontSize(10.5)
              .fontColor(
                this.canDraw()
                  ? paletteForMode(this.themeMode).accent
                  : paletteForMode(this.themeMode).textSub
              )
              .maxLines(1)
          }
        }
        .alignItems(HorizontalAlign.Start)
        .layoutWeight(1)

        if (this.isCompactLandscape()) {
          Row({ space: 4 }) {
            Button('<')
              .height(28)
              .width(26)
              .fontSize(12)
              .padding({ left: 0, right: 0 })
              .fontColor(paletteForMode(this.themeMode).text)
              .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
              .borderRadius(999)
              .accessibilityText(AppStrings.get('a11y_btn_back'))
              .onClick(() => {
                this.stepPageBy(-1);
              })
            Text(`${this.activePageDisplayIndex() + 1}/${Math.max(1, this.pages.length)}`)
              .fontSize(11)
              .fontWeight(FontWeight.Bold)
              .fontColor(paletteForMode(this.themeMode).text)
            Button('>')
              .height(28)
              .width(26)
              .fontSize(12)
              .padding({ left: 0, right: 0 })
              .fontColor(paletteForMode(this.themeMode).text)
              .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
              .borderRadius(999)
              .accessibilityText(WhiteboardStrings.pageLabel(Math.min(Math.max(1, this.pages.length), this.activePageDisplayIndex() + 2)))
              .onClick(() => {
                this.stepPageBy(1);
              })
            Button(WhiteboardStrings.addPage())
              .height(28)
              .width(28)
              .fontSize(14)
              .padding({ left: 0, right: 0 })
              .fontColor(paletteForMode(this.themeMode).onAccent)
              .backgroundColor(paletteForMode(this.themeMode).accent)
              .borderRadius(999)
              .enabled(this.canAdminBoard())
              .accessibilityText(WhiteboardStrings.pageLabel(this.pages.length + 1))
              .onClick(() => {
                this.addNewPage();
              })
          }
        }

        Button(WhiteboardStrings.landscapeToggle(this.isLandscape))
          .height(this.isCompactLandscape() ? 28 : 30)
          .fontSize(11)
          .fontWeight(FontWeight.Bold)
          .fontColor(
            this.isLandscape
              ? paletteForMode(this.themeMode).onAccent
              : paletteForMode(this.themeMode).text
          )
          .backgroundColor(
            this.isLandscape
              ? paletteForMode(this.themeMode).accent
              : paletteForMode(this.themeMode).surfaceAlt
          )
          .borderRadius(999)
          .padding({ left: 9, right: 9 })
          .accessibilityText(WhiteboardStrings.landscapeToggle(this.isLandscape))
          .onClick(() => {
            const next: boolean = !this.isLandscape;
            if (next) {
              this.enteredLandscapeHere = true;
            } else {
              this.enteredLandscapeHere = false;
            }
            this.onToggleLandscape(next);
          })

        Button(WhiteboardStrings.exportShort())
          .height(this.isCompactLandscape() ? 28 : 30)
          .fontSize(11)
          .fontColor(paletteForMode(this.themeMode).accent)
          .backgroundColor(paletteForMode(this.themeMode).accentSoft)
          .borderRadius(999)
          .padding({ left: 9, right: 9 })
          .accessibilityText(AppStrings.get('a11y_wb_export'))
          .onClick(() => {
            this.exportWhiteboardPng();
          })

        Button(this.isBlackboard ? WhiteboardStrings.blackboard() : WhiteboardStrings.whitepaper())
          .height(this.isCompactLandscape() ? 28 : 30)
          .fontSize(11)
          .fontColor(paletteForMode(this.themeMode).text)
          .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
          .borderRadius(999)
          .padding({ left: 9, right: 9 })
          .accessibilityText(AppStrings.get('a11y_wb_theme_toggle'))
          .onClick(() => {
            this.toggleThemeBoard();
          })

        if (this.canAdminBoard()) {
          Button(this.hostCollabLocked ? WhiteboardStrings.hostLockOn() : WhiteboardStrings.hostLockOff())
            .height(this.isCompactLandscape() ? 28 : 30)
            .fontSize(11)
            .fontColor(this.hostCollabLocked ? '#FFFFFFFF' : paletteForMode(this.themeMode).accent)
            .backgroundColor(
              this.hostCollabLocked
                ? paletteForMode(this.themeMode).warning
                : paletteForMode(this.themeMode).accentSoft
            )
            .borderRadius(999)
            .padding({ left: 9, right: 9 })
            .accessibilityText(this.hostCollabLocked ? WhiteboardStrings.hostLockOn() : WhiteboardStrings.hostLockOff())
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
      .padding({ top: this.isCompactLandscape() ? 6 : Math.max(10, this.topAvoidInsetVp + 6) })

      if (!this.isCompactLandscape()) {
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
            .enabled(this.canAdminBoard())
            .accessibilityText(WhiteboardStrings.pageLabel(this.pages.length + 1))
            .onClick(() => {
              this.addNewPage();
            })
        }
        .width('100%')
      }

      // Main aspect-preserving Canvas stage + anytime 2-finger pinch zoom & pan + single-finger drawing
      Stack({ alignContent: Alignment.Center }) {
        Canvas(this.ctx)
          .id('cohavora_whiteboard_canvas')
          .width('100%')
          .height('100%')
          .borderRadius(16)
          .onReady(() => {
            this.redrawCanvas();
          })
          .onSizeChange((_oldSize: SizeOptions, newSize: SizeOptions) => {
            const w: number = Number(newSize.width);
            const h: number = Number(newSize.height);
            if (w > 1 && h > 1 && (w !== this.canvasWidth || h !== this.canvasHeight)) {
              const prevW: number = this.canvasWidth;
              const prevH: number = this.canvasHeight;
              this.canvasWidth = w;
              this.canvasHeight = h;
              if (prevW > 1 && prevH > 1 && ((w > h) !== (prevW > prevH))) {
                this.viewportScale = MIN_VIEWPORT_SCALE;
                this.viewportOffsetX = 0;
                this.viewportOffsetY = 0;
              }
              this.redrawCanvas();
            }
          })
          .onTouch((event: TouchEvent) => {
            this.handleCanvasTouch(event);
          })

        if (
          Math.abs(this.viewportScale - 1.0) > 0.02 ||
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
            .accessibilityText(AppStrings.get('a11y_wb_zoom_reset'))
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
                  this.dismissTextPrompt();
                })

              Button(WhiteboardStrings.insertAction())
                .layoutWeight(1)
                .height(36)
                .fontSize(12)
                .fontColor(paletteForMode(this.themeMode).onAccent)
                .backgroundColor(paletteForMode(this.themeMode).accent)
                .borderRadius(12)
                .onClick(() => {
                  this.submitPendingText();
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

      if (this.isCompactLandscape()) {
        // Single-row compact toolbar in landscape to maximize 16:9 canvas height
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

            this.renderColorSwatch(0xFF2DD4BF, '#FF2DD4BF')
            this.renderColorSwatch(0xFF1F2329, this.isBlackboard ? '#FFF8FAFC' : '#FF1F2329')
            this.renderColorSwatch(0xFFEF4444, '#FFEF4444')
            this.renderColorSwatch(0xFFF59E0B, '#FFF59E0B')
            this.renderColorSwatch(0xFF38BDF8, '#FF38BDF8')
            this.renderColorSwatch(0xFF7C3AED, '#FF7C3AED')

            this.renderWidthChip(0.005, 6)
            this.renderWidthChip(0.00875, 10)
            this.renderWidthChip(0.015, 14)

            Button(WhiteboardStrings.undo())
              .height(30)
              .fontSize(11)
              .fontColor(paletteForMode(this.themeMode).text)
              .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
              .borderRadius(10)
              .padding({ left: 8, right: 8 })
              .enabled(this.canDraw())
              .accessibilityText(AppStrings.get('a11y_wb_undo'))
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
              .accessibilityText(AppStrings.get('a11y_wb_redo'))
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
              .enabled(this.canAdminBoard())
              .accessibilityText(AppStrings.get('a11y_wb_clear'))
              .onClick(() => {
                this.performClear();
              })
          }
          .padding({ left: 4, right: 4 })
        }
        .scrollable(ScrollDirection.Horizontal)
        .scrollBar(BarState.Off)
        .width('100%')
        .height(38)
      } else {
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
        .height(36)

        // Palette, stroke width & Undo/Redo/Clear bar
        Row({ space: 6 }) {
          this.renderColorSwatch(0xFF2DD4BF, '#FF2DD4BF')
          this.renderColorSwatch(0xFF1F2329, this.isBlackboard ? '#FFF8FAFC' : '#FF1F2329')
          this.renderColorSwatch(0xFFEF4444, '#FFEF4444')
          this.renderColorSwatch(0xFFF59E0B, '#FFF59E0B')
          this.renderColorSwatch(0xFF38BDF8, '#FF38BDF8')
          this.renderColorSwatch(0xFF7C3AED, '#FF7C3AED')

          Blank()

          this.renderWidthChip(0.005, 6)
          this.renderWidthChip(0.00875, 10)
          this.renderWidthChip(0.015, 14)

          Button(WhiteboardStrings.undo())
            .height(30)
            .fontSize(11)
            .fontColor(paletteForMode(this.themeMode).text)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(10)
            .padding({ left: 8, right: 8 })
            .enabled(this.canDraw())
            .accessibilityText(AppStrings.get('a11y_wb_undo'))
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
            .accessibilityText(AppStrings.get('a11y_wb_redo'))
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
            .enabled(this.canAdminBoard())
            .accessibilityText(AppStrings.get('a11y_wb_clear'))
            .onClick(() => {
              this.performClear();
            })
        }
        .width('100%')
        .padding({ bottom: 4 })
      }
    }
    .width('100%')
    .height('100%')
    .padding({
      left: this.isCompactLandscape() ? 8 : 12,
      right: this.isCompactLandscape() ? 8 : 12,
      bottom: this.isCompactLandscape() ? 6 : 10
    })
    .backgroundColor(paletteForMode(this.themeMode).bg)
  }
}
