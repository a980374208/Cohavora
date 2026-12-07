// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppearanceMode } from 'core_model';
import {
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_TOP_INSET_VP_KEY
} from 'core_designsystem';
import { AnnotationSyncBus } from 'core_media';
import { AnnotationStrings } from './AnnotationStrings';
import {
  ANN_STORAGE_DRAW_MODE,
  ANN_STORAGE_DUAL_WINDOW,
  AnnotationSubWindowController
} from './AnnotationSubWindowController';
import { ShareAnnotationCanvasStage } from './ShareAnnotationOverlay';

/**
 * Standalone or SubWindow-hosted 9-tool screen annotation screen (Plan A).
 * Switches cleanly between Draw Mode (`setWindowTouchable(true)`) and
 * Pass-through Mode (`setWindowTouchable(false)` / inline `HitTestMode.None`).
 */
@Component
export struct AnnotationScreen {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;

  @Prop roomHandle: number = 0;
  @Prop localIdentity: string = 'local';
  @Prop targetStreamId: string = 'screen_share';
  @Prop isSubWindowMode: boolean = false;
  @StorageLink(ANN_STORAGE_DRAW_MODE) drawMode: boolean = true;
  @StorageProp(ANN_STORAGE_DUAL_WINDOW) dualWindowActive: boolean = false;

  annotationBus: AnnotationSyncBus | null = null;
  subWindowController: AnnotationSubWindowController | null = null;
  onExit: () => void = () => {};

  private async handleToggleDrawMode(nextDraw: boolean): Promise<void> {
    this.drawMode = nextDraw;
    if (this.subWindowController !== null) {
      await this.subWindowController.setDrawMode(nextDraw);
    }
  }

  private async handleExit(): Promise<void> {
    if (this.subWindowController !== null) {
      await this.subWindowController.close();
    }
    this.onExit();
  }

  build() {
    Stack() {
      ShareAnnotationCanvasStage({
        roomHandle: this.roomHandle,
        localIdentity: this.localIdentity,
        targetStreamId: this.targetStreamId,
        drawMode: this.drawMode,
        showGlowingToggleBall: !this.dualWindowActive,
        hideBottomToolbar: this.isSubWindowMode && this.dualWindowActive,
        modeStatusLabel: this.isSubWindowMode
          ? `${AnnotationStrings.subWindowActive()} · ${this.drawMode ? AnnotationStrings.drawModeLabel() : AnnotationStrings.passThroughLabel()}`
          : `${AnnotationStrings.inlineActive()} · ${this.drawMode ? AnnotationStrings.drawModeLabel() : AnnotationStrings.passThroughLabel()}`,
        annotationBus: this.annotationBus,
        onToggleDrawMode: (nextDraw: boolean) => {
          this.handleToggleDrawMode(nextDraw);
        },
        onExit: () => {
          this.handleExit();
        }
      })
    }
    .width('100%')
    .height('100%')
    .padding({ top: this.isSubWindowMode ? 0 : Math.max(0, this.topAvoidInsetVp) })
    .backgroundColor(this.isSubWindowMode ? 'transparent' : '#FF0B111A')
    .hitTestBehavior(this.drawMode ? HitTestMode.Default : HitTestMode.None)
  }
}
