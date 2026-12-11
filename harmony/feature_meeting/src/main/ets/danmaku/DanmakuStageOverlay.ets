// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { displaySync } from '@kit.ArkGraphics2D';
import {
  DANMAKU_SIZE_LARGE,
  DANMAKU_SIZE_NORMAL,
  DANMAKU_STYLE_SCROLL,
  DANMAKU_STYLE_TOP_PINNED
} from 'core_kernel';
import { AppearanceMode } from 'core_model';
import { CohavoraPalette, paletteForMode } from 'core_designsystem';

export const DANMAKU_PALETTE_HEX: Array<string> = [
  '#FFFFFF',
  '#2DD4BF',
  '#FBBF24',
  '#FB7185',
  '#38BDF8',
  '#4ADE80',
  '#C084FC',
  '#F472B6'
];

// Discrete font specifications (vp units scale with screen density) to prevent glyph cache churn.
const DANMAKU_FONT_NORMAL: string = '600 20vp sans-serif';
const DANMAKU_FONT_LARGE: string = '700 24vp sans-serif';
const DANMAKU_LANE_HEIGHT_VP: number = 36;
const DANMAKU_PINNED_Y_OFFSET_VP: number = 14;
const DANMAKU_SCROLL_Y_OFFSET_VP: number = 54;
const DANMAKU_MAX_INPUT_CHARS: number = 80;

export interface DanmakuRenderItem {
  trackIndex: number;
  startTimeMs: number;
  durationMs: number;
  speedPxPerSec: number;
  estimatedWidthPx: number;
  colorIndex: number;
  sizeTier: number;
  style: number;
  isLocal: boolean;
  id: string;
  senderIdentity: string;
  senderName: string;
  text: string;
}

export interface DanmakuOverlayStrings {
  composerTitle: string;
  inputPlaceholder: string;
  sendLabel: string;
  cooldownFormat: string;
  sizeNormalLabel: string;
  sizeLargeLabel: string;
  styleScrollLabel: string;
  styleTopPinnedLabel: string;
  visibleOnLabel: string;
  visibleOffLabel: string;
  policyEnabledLabel: string;
  policyHostOnlyLabel: string;
  disabledBannerLabel: string;
  hostOnlyBannerLabel: string;
  closeLabel: string;
}

export const DEFAULT_DANMAKU_STRINGS: DanmakuOverlayStrings = {
  composerTitle: '弹幕互动',
  inputPlaceholder: '发送实时弹幕（最多 80 字）...',
  sendLabel: '发送',
  cooldownFormat: '冷却 {sec}s',
  sizeNormalLabel: '标准 20vp',
  sizeLargeLabel: '大字 24vp',
  styleScrollLabel: '滚动',
  styleTopPinnedLabel: '置顶',
  visibleOnLabel: '弹幕：开',
  visibleOffLabel: '弹幕：隐',
  policyEnabledLabel: '全员弹幕',
  policyHostOnlyLabel: '仅主持人',
  disabledBannerLabel: '主持人已关闭全房弹幕',
  hostOnlyBannerLabel: '当前仅主持人/联席主持人可发弹幕',
  closeLabel: '收起'
};

function resolvePaletteHex(colorIndex: number): string {
  if (colorIndex < 0 || colorIndex >= DANMAKU_PALETTE_HEX.length) {
    return DANMAKU_PALETTE_HEX[0];
  }
  return DANMAKU_PALETTE_HEX[colorIndex];
}

/**
 * Pass-through Canvas + displaySync danmaku overlay for the HarmonyOS meeting video stage.
 * Uses HitTestMode.None so double-tap, pinch-zoom, PIP drag, and remote control gestures
 * pass directly to underlying video/share components, and stops displaySync when idle/hidden.
 */
@ComponentV2
export struct DanmakuStageOverlay {
  @Param items: Array<DanmakuRenderItem> = [];
  @Param localVisible: boolean = true;
  @Param safeTopInsetVp: number = 12;

  @Event onViewportChanged: (
    widthVp: number,
    heightVp: number,
    trackCount: number,
    safeTopInsetVp: number
  ) => void = (_w: number, _h: number, _t: number, _top: number) => {};
  @Event onItemsExpired: () => void = () => {};

  private readonly settings: RenderingContextSettings = new RenderingContextSettings(true);
  private readonly canvasCtx: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.settings);
  private syncRunner: displaySync.DisplaySync | null = null;
  private syncActive: boolean = false;
  private canvasReady: boolean = false;
  private viewportWidth: number = 0;
  private viewportHeight: number = 0;
  private lastReportedWidth: number = 0;
  private lastReportedHeight: number = 0;
  private lastReportedTracks: number = 0;
  private lastReportedTopInset: number = -1;
  private lastPruneNotifyMs: number = 0;
  private readonly measuredWidthCache: Map<string, number> = new Map<string, number>();

  private readonly frameHandler: Callback<displaySync.IntervalInfo> = (_info: displaySync.IntervalInfo): void => {
    this.drawFrame();
  };

  aboutToAppear(): void {
    this.ensureDisplaySyncCreated();
    this.syncAnimationState();
  }

  aboutToDisappear(): void {
    this.teardownDisplaySync();
    this.measuredWidthCache.clear();
  }

  @Monitor('items', 'localVisible', 'safeTopInsetVp')
  onRenderInputsChanged(): void {
    this.syncAnimationState();
    if (this.canvasReady && (!this.localVisible || this.items.length === 0)) {
      this.clearCanvas();
    } else if (this.canvasReady && this.localVisible && this.items.length > 0) {
      this.drawFrame();
    }
  }

  private ensureDisplaySyncCreated(): void {
    if (this.syncRunner !== null) {
      return;
    }
    try {
      const runner: displaySync.DisplaySync = displaySync.create();
      runner.setExpectedFrameRateRange({ min: 30, max: 60, expected: 60 });
      runner.on('frame', this.frameHandler);
      this.syncRunner = runner;
    } catch (_) {
      this.syncRunner = null;
    }
  }

  private teardownDisplaySync(): void {
    if (this.syncRunner === null) {
      this.syncActive = false;
      return;
    }
    try {
      if (this.syncActive) {
        this.syncRunner.stop();
      }
      this.syncRunner.off('frame', this.frameHandler);
    } catch (_) {
    }
    this.syncActive = false;
    this.syncRunner = null;
  }

  private syncAnimationState(): void {
    const shouldRun: boolean = this.canvasReady && this.localVisible && this.items.length > 0;
    if (shouldRun) {
      this.ensureDisplaySyncCreated();
      if (this.syncRunner !== null && !this.syncActive) {
        try {
          this.syncRunner.start();
          this.syncActive = true;
        } catch (_) {
        }
      }
    } else {
      if (this.syncRunner !== null && this.syncActive) {
        try {
          this.syncRunner.stop();
        } catch (_) {
        }
      }
      this.syncActive = false;
    }
  }

  private clearCanvas(): void {
    this.measuredWidthCache.clear();
    if (!this.canvasReady || this.viewportWidth <= 0 || this.viewportHeight <= 0) {
      return;
    }
    this.canvasCtx.clearRect(0, 0, this.viewportWidth, this.viewportHeight);
  }

  private drawFrame(): void {
    if (!this.canvasReady || this.viewportWidth <= 0 || this.viewportHeight <= 0) {
      return;
    }
    if (!this.localVisible || this.items.length === 0) {
      this.clearCanvas();
      this.syncAnimationState();
      return;
    }

    const nowMs: number = Date.now();
    this.canvasCtx.clearRect(0, 0, this.viewportWidth, this.viewportHeight);

    let activeCount: number = 0;
    let sawExpired: boolean = false;
    const baseTop: number = Math.max(8, this.safeTopInsetVp);

    for (let i: number = 0; i < this.items.length; i++) {
      const item: DanmakuRenderItem = this.items[i];
      const elapsedMs: number = nowMs - item.startTimeMs;
      if (elapsedMs >= item.durationMs) {
        sawExpired = true;
        continue;
      }
      activeCount += 1;
      const safeElapsedSec: number = Math.max(0, elapsedMs) / 1000.0;

      this.canvasCtx.save();
      this.canvasCtx.font = item.sizeTier === DANMAKU_SIZE_LARGE ? DANMAKU_FONT_LARGE : DANMAKU_FONT_NORMAL;
      this.canvasCtx.textBaseline = 'top';
      this.canvasCtx.lineJoin = 'round';
      this.canvasCtx.lineWidth = 3.5;
      this.canvasCtx.strokeStyle = '#D9090D16';
      this.canvasCtx.fillStyle = resolvePaletteHex(item.colorIndex);

      if (item.style === DANMAKU_STYLE_TOP_PINNED) {
        const pinnedX: number = this.viewportWidth * 0.5;
        const pinnedY: number = baseTop + DANMAKU_PINNED_Y_OFFSET_VP;
        this.canvasCtx.textAlign = 'center';
        this.canvasCtx.strokeText(item.text, pinnedX, pinnedY);
        this.canvasCtx.fillText(item.text, pinnedX, pinnedY);
      } else {
        const cacheKey: string = `${item.id}_${item.sizeTier}`;
        let measuredW: number | undefined = this.measuredWidthCache.get(cacheKey);
        if (measuredW === undefined) {
          measuredW = this.canvasCtx.measureText(item.text).width;
          if (this.measuredWidthCache.size >= 64) {
            this.measuredWidthCache.clear();
          }
          this.measuredWidthCache.set(cacheKey, measuredW);
        }
        const durationSec: number = Math.max(0.5, item.durationMs / 1000.0);
        const minTraverseSpeed: number = (this.viewportWidth + measuredW) / durationSec;
        const speed: number = Math.max(item.speedPxPerSec, minTraverseSpeed);
        const x: number = this.viewportWidth - speed * safeElapsedSec;
        const y: number = baseTop + DANMAKU_SCROLL_Y_OFFSET_VP + item.trackIndex * DANMAKU_LANE_HEIGHT_VP;
        if (y + DANMAKU_LANE_HEIGHT_VP <= this.viewportHeight * 0.72) {
          this.canvasCtx.textAlign = 'left';
          this.canvasCtx.strokeText(item.text, x, y);
          this.canvasCtx.fillText(item.text, x, y);
        }
      }
      this.canvasCtx.restore();
    }

    if (activeCount === 0) {
      this.clearCanvas();
      if (this.syncRunner !== null && this.syncActive) {
        try {
          this.syncRunner.stop();
        } catch (_) {
        }
        this.syncActive = false;
      }
      this.onItemsExpired();
    } else if (sawExpired && nowMs - this.lastPruneNotifyMs >= 250) {
      this.lastPruneNotifyMs = nowMs;
      this.onItemsExpired();
    }
  }

  build() {
    Stack() {
      Canvas(this.canvasCtx)
        .width('100%')
        .height('100%')
        .hitTestBehavior(HitTestMode.None)
        .onReady(() => {
          this.canvasReady = true;
          this.syncAnimationState();
          this.drawFrame();
        })
        .onAreaChange((_oldArea: Area, newArea: Area) => {
          const w: number = Number(newArea.width);
          const h: number = Number(newArea.height);
          if (w > 0 && h > 0) {
            this.viewportWidth = w;
            this.viewportHeight = h;
            const tracks: number = w > h ? 5 : 4;
            const topInset: number = Math.max(0, Math.round(this.safeTopInsetVp));
            if (
              Math.abs(w - this.lastReportedWidth) >= 2 ||
              Math.abs(h - this.lastReportedHeight) >= 2 ||
              tracks !== this.lastReportedTracks ||
              topInset !== this.lastReportedTopInset
            ) {
              this.lastReportedWidth = w;
              this.lastReportedHeight = h;
              this.lastReportedTracks = tracks;
              this.lastReportedTopInset = topInset;
              this.onViewportChanged(w, h, tracks, topInset);
            }
          }
        })
    }
    .width('100%')
    .height('100%')
    .hitTestBehavior(HitTestMode.None)
  }
}

/**
 * Companion danmaku composer bar & host policy controls.
 */
@ComponentV2
export struct DanmakuComposerBar {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param policyEnabled: boolean = true;
  @Param hostOnly: boolean = false;
  @Param localVisible: boolean = true;
  @Param localIsAuthority: boolean = false;
  @Param cooldownRemainingMs: number = 0;
  @Param strings: DanmakuOverlayStrings = DEFAULT_DANMAKU_STRINGS;

  @Event onSendDanmaku: (text: string, colorIndex: number, sizeTier: number, style: number) => void =
    (_t: string, _c: number, _sz: number, _st: number) => {};
  @Event onToggleLocalVisible: (visible: boolean) => void = (_v: boolean) => {};
  @Event onUpdatePolicy: (enabled: boolean, hostOnly: boolean) => void =
    (_en: boolean, _ho: boolean) => {};
  @Event onClose: () => void = () => {};

  @Local private draftText: string = '';
  @Local private selectedColorIndex: number = 0;
  @Local private selectedSizeTier: number = DANMAKU_SIZE_NORMAL;
  @Local private selectedStyle: number = DANMAKU_STYLE_SCROLL;

  private readonly colorIndices: Array<number> = [0, 1, 2, 3, 4, 5, 6, 7];

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private canSend(): boolean {
    if (!this.policyEnabled) {
      return false;
    }
    if (this.hostOnly && !this.localIsAuthority) {
      return false;
    }
    return this.draftText.trim().length > 0 && this.cooldownRemainingMs <= 0;
  }

  private submitCurrent(): void {
    const trimmed: string = this.draftText.trim();
    if (trimmed.length === 0 || !this.canSend()) {
      return;
    }
    const effectiveStyle: number = this.localIsAuthority ? this.selectedStyle : DANMAKU_STYLE_SCROLL;
    this.onSendDanmaku(trimmed, this.selectedColorIndex, this.selectedSizeTier, effectiveStyle);
    this.draftText = '';
  }

  private cooldownText(): string {
    const sec: string = (Math.max(100, this.cooldownRemainingMs) / 1000.0).toFixed(1);
    return this.strings.cooldownFormat.replace('{sec}', sec);
  }

  build() {
    Column({ space: 10 }) {
      Row({ space: 8 }) {
        Text(this.strings.composerTitle)
          .fontSize(14)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .layoutWeight(1)

        Button(this.localVisible ? this.strings.visibleOnLabel : this.strings.visibleOffLabel)
          .height(28)
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.localVisible ? this.palette().accent : this.palette().textMuted)
          .backgroundColor(this.localVisible ? this.palette().accentSoft : this.palette().surfaceAlt)
          .borderRadius(999)
          .padding({ left: 10, right: 10 })
          .onClick(() => {
            this.onToggleLocalVisible(!this.localVisible);
          })

        if (this.localIsAuthority) {
          Button(this.strings.policyEnabledLabel)
            .height(28)
            .fontSize(11)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.policyEnabled ? this.palette().onAccent : this.palette().textMuted)
            .backgroundColor(this.policyEnabled ? this.palette().accent : this.palette().surfaceAlt)
            .borderRadius(999)
            .padding({ left: 10, right: 10 })
            .onClick(() => {
              this.onUpdatePolicy(!this.policyEnabled, this.hostOnly);
            })

          Button(this.strings.policyHostOnlyLabel)
            .height(28)
            .fontSize(11)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.hostOnly ? this.palette().warning : this.palette().textSub)
            .backgroundColor(this.hostOnly ? this.palette().warningSoft : this.palette().surfaceAlt)
            .borderRadius(999)
            .padding({ left: 10, right: 10 })
            .onClick(() => {
              this.onUpdatePolicy(this.policyEnabled, !this.hostOnly);
            })
        }

        Button(this.strings.closeLabel)
          .height(28)
          .fontSize(11)
          .fontColor(this.palette().textSub)
          .backgroundColor(this.palette().surfaceAlt)
          .borderRadius(999)
          .padding({ left: 10, right: 10 })
          .onClick(() => {
            this.onClose();
          })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      Row({ space: 8 }) {
        Row({ space: 6 }) {
          Repeat<number>(this.colorIndices)
            .each((ri: RepeatItem<number>) => {
              Button()
                .width(20)
                .height(20)
                .padding(0)
                .borderRadius(10)
                .backgroundColor(DANMAKU_PALETTE_HEX[ri.item])
                .border({
                  width: this.selectedColorIndex === ri.item ? 2.5 : 1,
                  color: this.selectedColorIndex === ri.item ? this.palette().accent : this.palette().border
                })
                .onClick(() => {
                  this.selectedColorIndex = ri.item;
                })
            })
            .key((idx: number) => String(idx))
        }
        .layoutWeight(1)

        Button(this.selectedSizeTier === DANMAKU_SIZE_LARGE ? this.strings.sizeLargeLabel : this.strings.sizeNormalLabel)
          .height(26)
          .fontSize(11)
          .fontColor(this.palette().text)
          .backgroundColor(this.palette().surfaceAlt)
          .borderRadius(8)
          .padding({ left: 8, right: 8 })
          .onClick(() => {
            this.selectedSizeTier =
              this.selectedSizeTier === DANMAKU_SIZE_LARGE ? DANMAKU_SIZE_NORMAL : DANMAKU_SIZE_LARGE;
          })

        if (this.localIsAuthority) {
          Button(
            this.selectedStyle === DANMAKU_STYLE_TOP_PINNED
              ? this.strings.styleTopPinnedLabel
              : this.strings.styleScrollLabel
          )
            .height(26)
            .fontSize(11)
            .fontColor(
              this.selectedStyle === DANMAKU_STYLE_TOP_PINNED
                ? this.palette().warning
                : this.palette().text
            )
            .backgroundColor(
              this.selectedStyle === DANMAKU_STYLE_TOP_PINNED
                ? this.palette().warningSoft
                : this.palette().surfaceAlt
            )
            .borderRadius(8)
            .padding({ left: 8, right: 8 })
            .onClick(() => {
              this.selectedStyle =
                this.selectedStyle === DANMAKU_STYLE_TOP_PINNED
                  ? DANMAKU_STYLE_SCROLL
                  : DANMAKU_STYLE_TOP_PINNED;
            })
        }
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      if (!this.policyEnabled) {
        Text(this.strings.disabledBannerLabel)
          .fontSize(12)
          .fontColor(this.palette().danger)
          .width('100%')
      } else if (this.hostOnly && !this.localIsAuthority) {
        Text(this.strings.hostOnlyBannerLabel)
          .fontSize(12)
          .fontColor(this.palette().warning)
          .width('100%')
      }

      Row({ space: 8 }) {
        TextInput({ text: this.draftText, placeholder: this.strings.inputPlaceholder })
          .layoutWeight(1)
          .height(38)
          .fontSize(13)
          .maxLength(DANMAKU_MAX_INPUT_CHARS)
          .fontColor(this.palette().text)
          .placeholderColor(this.palette().textMuted)
          .backgroundColor(this.palette().surfaceAlt)
          .borderRadius(12)
          .padding({ left: 12, right: 12 })
          .enabled(this.policyEnabled && (!this.hostOnly || this.localIsAuthority))
          .onChange((val: string) => {
            this.draftText = val;
          })
          .onSubmit(() => {
            this.submitCurrent();
          })

        Button(this.cooldownRemainingMs > 0 ? this.cooldownText() : this.strings.sendLabel)
          .height(38)
          .fontSize(13)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().onAccent)
          .backgroundColor(this.canSend() ? this.palette().accent : this.palette().textMuted)
          .borderRadius(12)
          .padding({ left: 14, right: 14 })
          .enabled(this.canSend())
          .onClick(() => {
            this.submitCurrent();
          })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)
    }
    .width('100%')
    .padding(12)
    .borderRadius(16)
    .backgroundColor(this.palette().glassBg)
    .border({ width: 1, color: this.palette().glassBorder })
  }
}
