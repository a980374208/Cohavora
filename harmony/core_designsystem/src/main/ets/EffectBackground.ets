// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { accessibility } from '@kit.AccessibilityKit';
import { deviceInfo } from '@kit.BasicServicesKit';
import { hilog } from '@kit.PerformanceAnalysisKit';
import { AppearanceMode } from 'core_model';
import {
  COHAVORA_CUSTOM_THEME_REV_KEY,
  COHAVORA_EFFECT_KEY,
  COHAVORA_THEME_MODE_KEY,
  CohavoraTheme,
  customThemeScrim,
  paletteForMode
} from './CohavoraTheme';

// Values follow visual_effects/effect.h. Native ownership stays in the entry module.
export enum EffectScene {
  LOGIN = 0,
  HOME = 1,
  HERO = 2,
  ASSISTANT = 3,
  MINUTES = 4,
  PANEL = 5,
  FULL_WINDOW = 6,
  FULL_SIDEBAR = 7,
  ROOM_PERIMETER = 8
}
export enum EffectState { IDLE = 0, PROCESSING = 1, COMPLETED = 2, FAILED = 3, SUSPENDED = 4 }

export interface EffectHost {
  attach: (surface: string, scene: number) => number;
  configure: (id: number, state: number, background: number, accent: number, density: number, mode: number) => void;
  detach: (id: number) => void;
  touch: (id: number, x: number, y: number, active: boolean) => void;
  ready: (id: number) => boolean;
}

export class EffectInput {
  static host: EffectHost | null = null;
  id: number = 0;
  widthVp: number = 1;
  heightVp: number = 1;

  handle(event: TouchEvent): void {
    if (this.id === 0) return;
    const point = event.touches[0];
    if (point !== undefined && (event.type === TouchType.Down || event.type === TouchType.Move)) {
      const w: number = Math.max(1, this.widthVp);
      const h: number = Math.max(1, this.heightVp);
      const nx: number = Math.max(0, Math.min(1, point.x / w));
      const ny: number = Math.max(0, Math.min(1, point.y / h));
      if (Number.isFinite(nx) && Number.isFinite(ny)) {
        EffectInput.host?.touch(this.id, nx, ny, true);
      }
    } else {
      EffectInput.host?.touch(this.id, 0, 0, false);
    }
  }
}

class EffectController extends XComponentController {
  created: (surface: string) => void = () => {};
  resized: (surface: string, rect: SurfaceRect) => void = () => {};
  destroyed: (surface: string) => void = () => {};

  override onSurfaceCreated(surface: string): void { this.created(surface); }
  override onSurfaceChanged(surface: string, rect: SurfaceRect): void { this.resized(surface, rect); }
  override onSurfaceDestroyed(surface: string): void { this.destroyed(surface); }
}

@Component
export struct EffectBackground {
  @Prop scene: EffectScene = EffectScene.LOGIN;
  @Prop @Watch('refresh') phase: EffectState = EffectState.IDLE;
  @Prop @Watch('refresh') renderBackground: boolean = true;
  @StorageLink(COHAVORA_EFFECT_KEY) @Watch('refresh') effectMode: string = 'nebula';
  @StorageLink(COHAVORA_CUSTOM_THEME_REV_KEY) @Watch('refresh') customThemeRev: number = 0;
  @StorageLink(COHAVORA_THEME_MODE_KEY) @Watch('refresh') themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink('cohavora_app_foreground') @Watch('refresh') foreground: boolean = true;
  @State private displayed: boolean = false;
  @State private reduced: boolean = false;
  input: EffectInput = new EffectInput();
  private controller: EffectController = new EffectController();
  private surface: string = '';
  private visible: boolean = true;
  private live: boolean = false;
  private timer: number = -1;
  private reduceChange: (reduced: boolean) => void = (reduced: boolean) => {
    this.reduced = reduced;
    if (reduced) this.release();
  };

  aboutToAppear(): void {
    this.live = true;
    if (deviceInfo.sdkApiVersion >= 23) {
      this.reduced = accessibility.isAnimationReduceEnabledSync();
      accessibility.onAnimationReduceStateChange(this.reduceChange);
    }
    this.controller.created = (sid: string) => {
      if (!this.live || this.reduced) return;
      this.release();
      this.visible = true;
      this.surface = sid;
      this.input.id = EffectInput.host?.attach(sid, this.scene) ?? 0;
      if (!this.input.id) hilog.warn(0, 'VisualEffects', 'Surface attachment unavailable');
      this.refresh();
    };
    this.controller.resized = (sid: string, rect: SurfaceRect) => {
      if (this.surface === sid) this.refresh();
    };
    this.controller.destroyed = (sid: string) => {
      if (this.surface === sid) this.release();
    };
  }

  aboutToDisappear(): void {
    this.live = false;
    if (deviceInfo.sdkApiVersion >= 23) {
      accessibility.offAnimationReduceStateChange(this.reduceChange);
    }
    this.release();
  }

  private release(): void {
    if (this.timer >= 0) clearTimeout(this.timer);
    this.timer = -1;
    if (this.input.id > 0) EffectInput.host?.detach(this.input.id);
    this.input.id = 0;
    this.surface = '';
    this.displayed = false;
    this.visible = true;
  }

  private firstFrame(id: number, remaining: number): void {
    this.timer = -1;
    if (this.input.id !== id || !this.live || !this.visible || !this.foreground) return;
    if (EffectInput.host?.ready(id)) {
      this.displayed = true;
    } else if (remaining > 0) {
      this.timer = setTimeout(() => this.firstFrame(id, remaining - 1), 50);
    } else {
      hilog.warn(0, 'VisualEffects', 'First frame timed out');
      this.release();
    }
  }

  private isFullContainerScene(): boolean {
    return (
      this.scene === EffectScene.FULL_WINDOW ||
      this.scene === EffectScene.HOME ||
      this.scene === EffectScene.ROOM_PERIMETER
    );
  }

  private refresh(): void {
    const id = this.input.id;
    if (id === 0 || !this.live) return;
    if (this.effectMode === 'off' || !this.renderBackground) {
      this.release();
      return;
    }
    const p = paletteForMode(this.themeMode);
    const state = this.visible && this.foreground ? this.phase : EffectState.SUSPENDED;
    const _rev: number = this.customThemeRev;
    if (_rev < 0) return;
    const modeCode: number = CohavoraTheme.visualEffectModeCode(this.effectMode);
    const bgColorHex: string = (
      this.scene === EffectScene.HOME ||
      this.scene === EffectScene.LOGIN ||
      this.scene === EffectScene.FULL_WINDOW ||
      this.scene === EffectScene.ROOM_PERIMETER
    ) ? p.bg : p.surface;
    EffectInput.host?.configure(
      id,
      state,
      Number.parseInt(bgColorHex.substring(1), 16) >>> 0,
      Number.parseInt(p.accent.substring(1), 16) >>> 0,
      this.getUIContext().vp2px(1),
      modeCode
    );
    if (!this.displayed && this.timer < 0 && state !== EffectState.SUSPENDED) this.firstFrame(id, 40);
  }

  build() {
    if (!this.reduced && this.effectMode !== 'off' && this.renderBackground) {
      Stack() {
        XComponent({ type: XComponentType.TEXTURE, controller: this.controller })
          .width('100%')
          .height(this.isFullContainerScene() ? '100%' : LayoutPolicy.matchParent)
          .opacity(this.displayed ? 1 : 0.001)
          .hitTestBehavior(HitTestMode.None)
          .accessibilityLevel('no')
          .onAreaChange((_previous: Area, current: Area) => {
            this.input.widthVp = Math.max(1, Number(current.width));
            this.input.heightVp = Math.max(1, Number(current.height));
          })
          .onVisibleAreaChange([0, 1], (_expanding: boolean, ratio: number) => {
            this.visible = ratio > 0;
            this.refresh();
          })

        if (this.effectMode === 'custom' && this.displayed) {
          Column()
            .width('100%')
            .height(this.isFullContainerScene() ? '100%' : LayoutPolicy.matchParent)
            .backgroundColor(customThemeScrim(paletteForMode(this.themeMode)))
            .hitTestBehavior(HitTestMode.None)
            .accessibilityLevel('no')
        }
      }
      .width('100%')
      .height(this.isFullContainerScene() ? '100%' : LayoutPolicy.matchParent)
      .hitTestBehavior(HitTestMode.None)
      .accessibilityLevel('no')
    }
  }
}
