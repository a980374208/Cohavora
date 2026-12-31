// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { display, PiPWindow, window } from '@kit.ArkUI';
import { abilityAccessCtrl, bundleManager, common, Permissions } from '@kit.AbilityKit';
import { deviceInfo } from '@kit.BasicServicesKit';

export const ANNOTATION_SUBWINDOW_NAME: string = 'cohavora_annotation_subwindow';
export const ANN_TOOLBAR_SUBWINDOW_NAME: string = 'cohavora_annotation_toolbar';
export const ANN_STORAGE_DRAW_MODE: string = 'cohavora_ann_draw_mode';
export const ANN_STORAGE_ACTION_SEQ: string = 'cohavora_ann_action_seq';
export const ANN_STORAGE_ACTION_CMD: string = 'cohavora_ann_action_cmd';
export const ANN_STORAGE_DUAL_WINDOW: string = 'cohavora_ann_dual_window';
export const ANN_STORAGE_TOOL: string = 'cohavora_ann_tool';
export const ANN_STORAGE_COLOR: string = 'cohavora_ann_color';

export interface AnnotationOverlayCapability {
  subWindowSupported: boolean;
  pipSupported: boolean;
  aclBackgroundOverlayAvailable: boolean;
}

export interface ParentWindowBounds {
  leftPx: number;
  topPx: number;
  widthPx: number;
  heightPx: number;
  density: number;
}

/**
 * Adaptive overlay window factory (Decision D1):
 * - Runtime checks `ohos.permission.SYSTEM_FLOAT_WINDOW` via AtManager without declaring it in module.json5.
 * - Uses `TYPE_FLOAT` only when enterprise ACL grant is active; otherwise falls back to in-app `SubWindow`.
 */
export class OverlayWindowAdapter {
  public static hasSystemFloatPermission(): boolean {
    try {
      const info = bundleManager.getBundleInfoForSelfSync(
        bundleManager.BundleFlag.GET_BUNDLE_INFO_WITH_APPLICATION
      );
      const tokenId: number = info.appInfo.accessTokenId;
      const mgr: abilityAccessCtrl.AtManager = abilityAccessCtrl.createAtManager();
      const status = mgr.verifyAccessTokenSync(
        tokenId,
        'ohos.permission.SYSTEM_FLOAT_WINDOW' as Permissions
      );
      return status === abilityAccessCtrl.GrantStatus.PERMISSION_GRANTED;
    } catch (_err) {
      return false;
    }
  }

  public static async resolveParentBounds(windowStage: window.WindowStage | null): Promise<ParentWindowBounds> {
    let leftPx: number = 0;
    let topPx: number = 0;
    let widthPx: number = 1080;
    let heightPx: number = 2400;
    let density: number = 3;
    try {
      const d = display.getDefaultDisplaySync();
      if (d.densityPixels > 0) {
        density = d.densityPixels;
      }
      if (d.width > 0) {
        widthPx = d.width;
      }
      if (d.height > 0) {
        heightPx = d.height;
      }
    } catch (_dErr) {
    }
    if (windowStage !== null) {
      try {
        const mainWin: window.Window = await windowStage.getMainWindow();
        const props: window.WindowProperties = mainWin.getWindowProperties();
        if (props.windowRect.width > 0 && props.windowRect.height > 0) {
          leftPx = props.windowRect.left;
          topPx = props.windowRect.top;
          widthPx = props.windowRect.width;
          heightPx = props.windowRect.height;
        }
        try {
          const densityInfo: window.WindowDensityInfo = mainWin.getWindowDensityInfo();
          if (densityInfo.customDensity > 0) {
            density = densityInfo.customDensity;
          } else if (densityInfo.systemDensity > 0) {
            density = densityInfo.systemDensity;
          } else if (densityInfo.defaultDensity > 0) {
            density = densityInfo.defaultDensity;
          }
        } catch (_denErr) {
        }
      } catch (_wErr) {
      }
    }
    return {
      leftPx: leftPx,
      topPx: topPx,
      widthPx: widthPx,
      heightPx: heightPx,
      density: density
    };
  }

  public static async openAdaptiveWindow(
    windowStage: window.WindowStage,
    context: common.UIAbilityContext | null,
    name: string,
    pageRoute: string,
    widthPx: number,
    heightPx: number,
    xPx: number,
    yPx: number,
    touchable: boolean
  ): Promise<window.Window | null> {
    if (context !== null && OverlayWindowAdapter.hasSystemFloatPermission()) {
      let floatWin: window.Window | null = null;
      try {
        floatWin = await window.createWindow({
          name: name,
          windowType: window.WindowType.TYPE_FLOAT,
          ctx: context
        });
        await floatWin.setUIContent(pageRoute);
        floatWin.setWindowBackgroundColor('#00000000');
        if (widthPx > 0 && heightPx > 0) {
          await floatWin.resize(widthPx, heightPx);
          await floatWin.moveWindowTo(xPx, yPx);
        } else {
          await floatWin.setWindowLayoutFullScreen(true);
        }
        await floatWin.setWindowTouchable(touchable);
        await floatWin.showWindow();
        return floatWin;
      } catch (_err) {
        if (floatWin !== null) await floatWin.destroyWindow().catch(() => {});
      }
    }

    let sub: window.Window | null = null;
    try {
      const subOpts: window.SubWindowOptions = {
        title: '',
        decorEnabled: false,
        zLevel: 100,
        outlineEnabled: false
      };
      if (deviceInfo.sdkApiVersion >= 26) {
        subOpts.zLevelAboveParentLoosened = true;
      }
      sub = await windowStage.createSubWindowWithOptions(name, subOpts);
      await sub.setUIContent(pageRoute);
      sub.setWindowBackgroundColor('#00000000');
      if (widthPx > 0 && heightPx > 0) {
        await sub.resize(widthPx, heightPx);
        await sub.moveWindowTo(xPx, yPx);
      } else {
        await sub.setWindowLayoutFullScreen(true);
      }
      await sub.setWindowTouchable(touchable);
      await sub.showWindow();
      return sub;
    } catch (_err) {
      if (sub !== null) await sub.destroyWindow().catch(() => {});
      return null;
    }
  }
}

/**
 * Dual-Window HarmonyOS controller for screen-share annotation (D1 anti-deadlock):
 * 1) Full-screen canvas window: switches touchable between Draw Mode (`true`) and Pass-through (`false`).
 * 2) Independent floating toolbar window: ALWAYS remains touchable (`true`) so users can toggle back, undo, clear, or stop share.
 */
export class AnnotationSubWindowController {
  private revision: number = 0;
  private opening: Promise<boolean> | null = null;
  private subWindow: window.Window | null = null;
  private toolbarWindow: window.Window | null = null;
  private drawModeEnabled: boolean = true;
  private toolbarBounds: ParentWindowBounds | null = null;
  private toolbarX: number = 0;
  private toolbarY: number = 0;
  private toolbarW: number = 0;
  private toolbarH: number = 0;

  public static probeCapabilities(): AnnotationOverlayCapability {
    let pipSupported: boolean = false;
    try {
      pipSupported = PiPWindow.isPiPEnabled();
    } catch (_err) {
      pipSupported = false;
    }
    return {
      subWindowSupported: true,
      pipSupported: pipSupported,
      aclBackgroundOverlayAvailable: OverlayWindowAdapter.hasSystemFloatPermission()
    };
  }

  public isOpen(): boolean {
    return this.subWindow !== null && this.toolbarWindow !== null;
  }

  public isDrawMode(): boolean {
    return this.drawModeEnabled;
  }

  public async open(
    windowStage: window.WindowStage,
    contentPageRoute: string,
    toolbarPageRoute: string = 'pages/AnnotationToolbarWindowPage',
    context: common.UIAbilityContext | null = null
  ): Promise<boolean> {
    if (this.opening !== null) return this.opening;
    if (this.isOpen()) {
      const revision: number = this.revision;
      await this.setDrawMode(true);
      return this.revision === revision && this.isOpen();
    }
    const revision: number = ++this.revision;
    const task = this.openWindows(revision, windowStage, contentPageRoute, toolbarPageRoute, context);
    this.opening = task;
    try {
      return await task;
    } finally {
      if (this.opening === task) this.opening = null;
    }
  }

  private async openWindows(
    revision: number,
    windowStage: window.WindowStage,
    contentPageRoute: string,
    toolbarPageRoute: string,
    context: common.UIAbilityContext | null
  ): Promise<boolean> {
    try {
      this.drawModeEnabled = true;
      AppStorage.setOrCreate(ANN_STORAGE_DRAW_MODE, this.drawModeEnabled);
      AppStorage.setOrCreate(ANN_STORAGE_DUAL_WINDOW, false);
      const bounds: ParentWindowBounds = await OverlayWindowAdapter.resolveParentBounds(windowStage);
      if (this.revision !== revision) return false;
      const canvasWin: window.Window | null = await OverlayWindowAdapter.openAdaptiveWindow(
        windowStage,
        context,
        ANNOTATION_SUBWINDOW_NAME,
        contentPageRoute,
        bounds.widthPx,
        bounds.heightPx,
        bounds.leftPx,
        bounds.topPx,
        this.drawModeEnabled
      );
      if (this.revision !== revision) {
        if (canvasWin !== null) await canvasWin.destroyWindow().catch(() => {});
        return false;
      }
      if (canvasWin === null) return false;
      this.subWindow = canvasWin;

      const marginPx: number = Math.round(16 * bounds.density);
      const maxBarW: number = Math.max(1, bounds.widthPx - marginPx);
      const barW: number = Math.min(Math.round(420 * bounds.density), maxBarW);
      const barH: number = Math.min(Math.max(120, Math.round(58 * bounds.density)), Math.max(120, bounds.heightPx - marginPx * 2));
      const barX: number = bounds.leftPx + Math.max(0, Math.floor((bounds.widthPx - barW) * 0.5));
      const barY: number = bounds.topPx + Math.max(0, bounds.heightPx - barH - Math.round(32 * bounds.density));

      const barWin: window.Window | null = await OverlayWindowAdapter.openAdaptiveWindow(
        windowStage,
        context,
        ANN_TOOLBAR_SUBWINDOW_NAME,
        toolbarPageRoute,
        barW,
        barH,
        barX,
        barY,
        true
      );
      if (this.revision !== revision) {
        if (barWin !== null) await barWin.destroyWindow().catch(() => {});
        return false;
      }
      if (barWin === null) {
        // Pass-through disables touch on the entire canvas window. The host
        // already offers inline annotation if the independent toolbar fails.
        await this.close();
        return false;
      }
      this.toolbarWindow = barWin;
      this.toolbarBounds = bounds;
      this.toolbarX = barX;
      this.toolbarY = barY;
      this.toolbarW = barW;
      this.toolbarH = barH;
      AppStorage.setOrCreate(ANN_STORAGE_TOOL, 'pen');
      AppStorage.setOrCreate(ANN_STORAGE_COLOR, 0xFFEF4444);
      AppStorage.setOrCreate(ANN_STORAGE_DUAL_WINDOW, true);
      return true;
    } catch (_err) {
      if (this.revision === revision) await this.close();
      return false;
    }
  }

  public async setDrawMode(drawMode: boolean): Promise<void> {
    this.drawModeEnabled = drawMode;
    AppStorage.setOrCreate(ANN_STORAGE_DRAW_MODE, drawMode);
    if (this.subWindow !== null) {
      try {
        await this.subWindow.setWindowTouchable(drawMode);
      } catch (_err) {
      }
    }
    if (this.toolbarWindow !== null) {
      try {
        await this.toolbarWindow.setWindowTouchable(true);
      } catch (_err) {
      }
    }
  }

  public async toggleDrawMode(): Promise<boolean> {
    const next: boolean = !this.drawModeEnabled;
    await this.setDrawMode(next);
    return next;
  }

  public dispatchToolbarAction(cmd: string): void {
    const prev: number = (AppStorage.get<number>(ANN_STORAGE_ACTION_SEQ) ?? 0);
    AppStorage.setOrCreate(ANN_STORAGE_ACTION_CMD, cmd);
    AppStorage.setOrCreate(ANN_STORAGE_ACTION_SEQ, prev + 1);
  }

  public setSelectedTool(tool: string): void {
    AppStorage.setOrCreate(ANN_STORAGE_TOOL, tool);
    this.dispatchToolbarAction(`tool:${tool}`);
  }

  public setSelectedColor(colorArgb: number): void {
    AppStorage.setOrCreate(ANN_STORAGE_COLOR, colorArgb);
    this.dispatchToolbarAction(`color:${colorArgb}`);
  }

  public moveToolbarBy(dxVp: number, dyVp: number): void {
    const win: window.Window | null = this.toolbarWindow;
    const bounds: ParentWindowBounds | null = this.toolbarBounds;
    if (win === null || bounds === null) {
      return;
    }
    const density: number = bounds.density > 0 ? bounds.density : 3;
    const minX: number = bounds.leftPx;
    const minY: number = bounds.topPx;
    const maxX: number = Math.max(minX, bounds.leftPx + bounds.widthPx - this.toolbarW);
    const maxY: number = Math.max(minY, bounds.topPx + bounds.heightPx - this.toolbarH);
    const nextX: number = Math.max(minX, Math.min(maxX, Math.round(this.toolbarX + dxVp * density)));
    const nextY: number = Math.max(minY, Math.min(maxY, Math.round(this.toolbarY + dyVp * density)));
    if (nextX === this.toolbarX && nextY === this.toolbarY) {
      return;
    }
    this.toolbarX = nextX;
    this.toolbarY = nextY;
    win.moveWindowTo(nextX, nextY).catch(() => {});
  }

  public async close(): Promise<void> {
    ++this.revision;
    this.opening = null;
    const canvasWin: window.Window | null = this.subWindow;
    const barWin: window.Window | null = this.toolbarWindow;
    this.subWindow = null;
    this.toolbarWindow = null;
    this.toolbarBounds = null;
    AppStorage.setOrCreate(ANN_STORAGE_DUAL_WINDOW, false);
    if (barWin !== null) {
      try {
        await barWin.destroyWindow();
      } catch (_err) {
      }
    }
    if (canvasWin !== null) {
      try {
        await canvasWin.destroyWindow();
      } catch (_err) {
      }
    }
  }
}
