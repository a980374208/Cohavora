// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { KernelTrackSource } from 'core_kernel';
import { AppStrings, AppearanceMode } from 'core_model';
import {
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraPalette,
  StatusBadgePill,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';
import { NativeVideoXComponent, VideoEffectDiagnosticsUi } from 'core_media';
import {
  VideoEffectsConfigState,
  VideoEffectsSheet,
  VideoEffectsSheetStrings,
  VideoPluginCatalogItem,
  VideoSchemaControlItem,
  VirtualBgPresetItem,
  createDefaultVideoEffectsConfigState,
  defaultVideoEffectsSheetStrings
} from './VideoEffectsSheet';

/**
 * Full-screen split-screen live preview overlay hosting V1 NativeVideoXComponent
 * alongside V2 VideoEffectsSheet (API 20 prohibits nesting V1 inside V2).
 */
@Component
export struct VideoEffectsSplitOverlay {
  @StorageLink(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;
  @StorageLink(COHAVORA_BOTTOM_INSET_VP_KEY) bottomAvoidInsetVp: number = 0;

  @Prop themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Prop config: VideoEffectsConfigState = createDefaultVideoEffectsConfigState();
  @Prop virtualBgPresets: Array<VirtualBgPresetItem> = [];
  @Prop pluginCatalog: Array<VideoPluginCatalogItem> = [];
  @Prop schemaControls: Array<VideoSchemaControlItem> = [];
  @Prop e2eeRequired: boolean = false;
  @Prop e2eeBlockedPluginId: string = '';
  @Prop statusMessage: string = '';
  @Prop strings: VideoEffectsSheetStrings = defaultVideoEffectsSheetStrings();
  @Prop videoDiagnostics: VideoEffectDiagnosticsUi | null = null;
  @Prop initialTabIndex: number = 0;

  @Prop isInMeeting: boolean = false;
  @Prop roomHandle: number = 0;
  @Prop participantIdentity: string = '';
  @Prop trackSid: string = '';
  @Prop cameraActive: boolean = false;
  @Prop cameraPermissionDenied: boolean = false;
  @Prop frontCamera: boolean = true;
  @Prop mirrorLocalCamera: boolean = true;
  @Prop isSecure: boolean = false;
  @Prop surfaceComponentId: string = 'cohavora_effects_live_preview';

  onSelectVirtualBgPreset: (preset: VirtualBgPresetItem) => void = (_p: VirtualBgPresetItem) => {};
  onAddCustomVirtualBg: (sandboxPath: string, title: string) => void = (_path: string, _title: string) => {};
  onRemoveCustomVirtualBg: (presetId: string) => void = (_id: string) => {};
  onUpdateConfig: (nextConfig: VideoEffectsConfigState) => void = (_cfg: VideoEffectsConfigState) => {};
  onResetBeauty: () => void = () => {};
  onResetReshape: () => void = () => {};
  onResetAll: () => void = () => {};
  onSetPluginActive: (pluginId: string, active: boolean) => void = (_pid: string, _act: boolean) => {};
  onInspectPluginSchema: (pluginId: string) => void = (_pid: string) => {};
  onUpdateSchemaValue: (path: string, rawValue: string) => void = (_path: string, _val: string) => {};
  onSwitchCamera?: () => void;
  onEnableCamera?: () => void;
  onCompareOriginalChanged?: (comparing: boolean) => void;
  onRefreshVideoDiagnostics?: () => void;
  onRetryVisionPackDownload?: () => void;
  onClose: () => void = () => {};

  @State private isLandscape: boolean = false;
  @State private isDraggingSlider: boolean = false;
  @State private isComparingOriginal: boolean = false;
  private diagTimerId: number = -1;

  aboutToAppear(): void {
    this.onRefreshVideoDiagnostics?.();
    if (this.diagTimerId < 0) {
      this.diagTimerId = setInterval(() => {
        this.onRefreshVideoDiagnostics?.();
      }, 2500);
    }
  }

  aboutToDisappear(): void {
    if (this.diagTimerId >= 0) {
      clearInterval(this.diagTimerId);
      this.diagTimerId = -1;
    }
    if (this.isComparingOriginal) {
      this.isComparingOriginal = false;
      this.onCompareOriginalChanged?.(false);
    }
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private aiDownloading(): boolean {
    const d: VideoEffectDiagnosticsUi | null = this.videoDiagnostics;
    return d !== null && (d.packDownloading || d.activationMode === 'pack_downloading');
  }

  private aiRealModelActive(): boolean {
    const d: VideoEffectDiagnosticsUi | null = this.videoDiagnostics;
    return d !== null && (
      d.realModelActive ||
      d.activationMode === 'real_model' ||
      d.activationMode === 'platform_vision'
    );
  }

  private aiStatusText(): string {
    if (this.aiDownloading()) {
      return this.strings.aiStatusDownloadingLabel ?? AppStrings.get('effects_ai_status_downloading');
    }
    if (this.aiRealModelActive()) {
      const base: string = this.strings.aiStatusRealModelLabel ?? AppStrings.get('effects_ai_status_ready');
      const backend: string = this.videoDiagnostics !== null ? this.videoDiagnostics.backendKind.trim() : '';
      return backend.length > 0 && backend !== 'unknown' ? `${base} · ${backend}` : base;
    }
    return this.strings.aiStatusFallbackLabel ?? AppStrings.get('effects_ai_status_fallback');
  }

  private aiStatusTone(): StatusBadgeTone {
    if (this.aiDownloading()) {
      return StatusBadgeTone.ACCENT;
    }
    if (this.aiRealModelActive()) {
      return StatusBadgeTone.SUCCESS;
    }
    return StatusBadgeTone.WARNING;
  }

  private compareHoldText(): string {
    return this.strings.compareOriginalLabel ?? AppStrings.get('effects_compare_original');
  }

  private compareActiveBannerText(): string {
    if (this.isInMeeting) {
      return this.strings.compareOriginalActiveLabel ?? AppStrings.get('effects_compare_active_meeting');
    }
    return this.strings.compareOriginalActivePlainLabel ?? AppStrings.get('effects_compare_active_plain');
  }

  private cameraOffHintText(): string {
    if (this.cameraPermissionDenied) {
      return this.strings.previewPermissionDeniedHint ?? AppStrings.get('effects_preview_perm_denied');
    }
    return this.strings.previewCameraOffHint ?? AppStrings.get('effects_preview_cam_off');
  }

  private cameraEnableBtnText(): string {
    if (this.cameraPermissionDenied) {
      return this.strings.previewGrantCameraBtn ?? AppStrings.get('effects_preview_grant_cam');
    }
    return this.strings.previewEnableCameraBtn ?? AppStrings.get('effects_preview_enable_cam');
  }

  private setComparingState(active: boolean): void {
    if (this.isComparingOriginal === active) {
      return;
    }
    this.isComparingOriginal = active;
    this.onCompareOriginalChanged?.(active);
  }

  @Builder
  private renderPreviewPane() {
    Stack({ alignContent: Alignment.Center }) {
      if (this.cameraActive) {
        NativeVideoXComponent({
          roomHandle: this.isInMeeting ? this.roomHandle : 0,
          participantIdentity: this.isInMeeting ? this.participantIdentity : '',
          trackSid: this.isInMeeting ? this.trackSid : '',
          trackSource: KernelTrackSource.CAMERA,
          isLocalCamera: true,
          surfaceComponentId: this.surfaceComponentId,
          mirrorHorizontal: this.mirrorLocalCamera && this.frontCamera,
          isSecure: this.isSecure,
          placeholderColor: '#FF000000'
        })
          .width('100%')
          .height('100%')
      } else {
        Column({ space: 10 }) {
          Text(this.cameraOffHintText())
            .fontSize(13.5)
            .fontWeight(FontWeight.Medium)
            .fontColor('#FFE2E8F0')
            .textAlign(TextAlign.Center)
          if (this.onEnableCamera !== undefined) {
            Button(this.cameraEnableBtnText())
              .height(38)
              .borderRadius(999)
              .fontSize(13)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().onAccent)
              .backgroundColor(this.palette().accent)
              .padding({ left: 18, right: 18 })
              .onClick(() => {
                this.onEnableCamera?.();
              })
          }
        }
        .padding(16)
        .alignItems(HorizontalAlign.Center)
      }

      // Top overlay row: AI status pill (left) + switch camera (right)
      Row({ space: 8 }) {
        Row() {
          StatusBadgePill({
            text: this.aiStatusText(),
            tone: this.aiStatusTone()
          })
        }
        .onClick(() => {
          if (!this.aiDownloading() && !this.aiRealModelActive() && this.onRetryVisionPackDownload !== undefined) {
            this.onRetryVisionPackDownload();
            this.onRefreshVideoDiagnostics?.();
          }
        })

        Blank()

        if (this.cameraActive && this.onSwitchCamera !== undefined) {
          Button() {
            SymbolGlyph($r('sys.symbol.arrow_triangle_2_circlepath_camera'))
              .fontSize(18)
              .fontColor(['#FFFFFFFF'])
          }
          .accessibilityText(this.strings.switchCameraLabel ?? AppStrings.get('effects_switch_camera'))
          .width(36)
          .height(36)
          .borderRadius(18)
          .backgroundColor('#990F172A')
          .onClick(() => {
            this.onSwitchCamera?.();
          })
        }
      }
      .width('100%')
      .padding({
        left: 12,
        right: 12,
        top: Math.max(10, this.topAvoidInsetVp + 8)
      })
      .position({ x: 0, y: 0 })
      .alignItems(VerticalAlign.Center)

      // Bottom overlay row: comparing banner (left) + hold-to-compare pill (right)
      Row({ space: 8 }) {
        if (this.isComparingOriginal) {
          Text(this.compareActiveBannerText())
            .fontSize(11)
            .fontWeight(FontWeight.Medium)
            .fontColor('#FFFFFFFF')
            .backgroundColor('#CC0F172A')
            .border({ width: 1, color: '#55FFFFFF' })
            .borderRadius(999)
            .padding({ left: 10, right: 10, top: 5, bottom: 5 })
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .constraintSize({ maxWidth: '62%' })
        }

        Blank()

        if (this.onCompareOriginalChanged !== undefined) {
          Row({ space: 4 }) {
            Text(this.compareHoldText())
              .fontSize(11.5)
              .fontWeight(FontWeight.Bold)
              .fontColor('#FFFFFFFF')
          }
          .height(32)
          .padding({ left: 12, right: 12 })
          .borderRadius(999)
          .backgroundColor(this.isComparingOriginal ? this.palette().accent : '#B80F172A')
          .border({
            width: 1,
            color: this.isComparingOriginal ? '#FFFFFFFF' : '#44FFFFFF'
          })
          .onTouch((event: TouchEvent) => {
            if (event.type === TouchType.Down) {
              this.setComparingState(true);
            } else if (event.type === TouchType.Up || event.type === TouchType.Cancel) {
              this.setComparingState(false);
            }
          })
        }
      }
      .width('100%')
      .padding({ left: 12, right: 12, bottom: 12 })
      .position({ x: 0, y: '100%' })
      .translate({ y: -44 })
      .alignItems(VerticalAlign.Bottom)
    }
    .width('100%')
    .height('100%')
    .backgroundColor('#FF000000')
    .clip(true)
  }

  @Builder
  private renderPanelContent() {
    Stack() {
      Column()
        .width('100%')
        .height('100%')
        .backgroundColor(this.palette().surface)
        .opacity(this.isDraggingSlider ? 0.48 : 0.90)
        .animation({ duration: 160, curve: Curve.EaseOut })
        .borderRadius(
          this.isLandscape
            ? { topLeft: 20, bottomLeft: 20, topRight: 0, bottomRight: 0 }
            : { topLeft: 20, topRight: 20, bottomLeft: 0, bottomRight: 0 }
        )

      Column() {
        VideoEffectsSheet({
          themeMode: this.themeMode,
          config: this.config,
          virtualBgPresets: this.virtualBgPresets,
          pluginCatalog: this.pluginCatalog,
          schemaControls: this.schemaControls,
          e2eeRequired: this.e2eeRequired,
          e2eeBlockedPluginId: this.e2eeBlockedPluginId,
          statusMessage: this.statusMessage,
          strings: this.strings,
          initialTabIndex: this.initialTabIndex,
          bottomSafeInsetVp: this.bottomAvoidInsetVp,
          transparentSurface: true,
          onSelectVirtualBgPreset: (preset: VirtualBgPresetItem) => {
            this.onSelectVirtualBgPreset(preset);
          },
          onAddCustomVirtualBg: (sandboxPath: string, title: string) => {
            this.onAddCustomVirtualBg(sandboxPath, title);
          },
          onRemoveCustomVirtualBg: (presetId: string) => {
            this.onRemoveCustomVirtualBg(presetId);
          },
          onUpdateConfig: (nextConfig: VideoEffectsConfigState) => {
            this.onUpdateConfig(nextConfig);
          },
          onResetBeauty: () => {
            this.onResetBeauty();
          },
          onResetReshape: () => {
            this.onResetReshape();
          },
          onResetAll: () => {
            this.onResetAll();
          },
          onSetPluginActive: (pluginId: string, active: boolean) => {
            this.onSetPluginActive(pluginId, active);
          },
          onInspectPluginSchema: (pluginId: string) => {
            this.onInspectPluginSchema(pluginId);
          },
          onUpdateSchemaValue: (path: string, rawValue: string) => {
            this.onUpdateSchemaValue(path, rawValue);
          },
          onSliderDragChanged: (dragging: boolean) => {
            this.isDraggingSlider = dragging;
          },
          onClose: () => {
            this.setComparingState(false);
            this.onClose();
          }
        })
      }
      .width('100%')
      .height('100%')
      .padding({ top: this.isLandscape ? Math.max(0, this.topAvoidInsetVp) : 0 })
    }
    .width('100%')
    .height('100%')
    .clip(true)
    .borderRadius(
      this.isLandscape
        ? { topLeft: 20, bottomLeft: 20, topRight: 0, bottomRight: 0 }
        : { topLeft: 20, topRight: 20, bottomLeft: 0, bottomRight: 0 }
    )
  }

  build() {
    Stack() {
      if (this.isLandscape) {
        Row({ space: 0 }) {
          Column() {
            this.renderPreviewPane()
          }
          .layoutWeight(110)
          .height('100%')

          Column() {
            this.renderPanelContent()
          }
          .layoutWeight(90)
          .height('100%')
        }
        .width('100%')
        .height('100%')
      } else {
        Column({ space: 0 }) {
          Column() {
            this.renderPreviewPane()
          }
          .width('100%')
          .layoutWeight(115)

          Column() {
            this.renderPanelContent()
          }
          .width('100%')
          .layoutWeight(95)
        }
        .width('100%')
        .height('100%')
      }
    }
    .width('100%')
    .height('100%')
    .backgroundColor('#FF000000')
    .hitTestBehavior(HitTestMode.BLOCK_HIERARCHY)
    .onAreaChange((_oldArea: Area, newArea: Area) => {
      const w: number = Number(newArea.width);
      const h: number = Number(newArea.height);
      if (w > 0 && h > 0) {
        const nextLandscape: boolean = w > h;
        if (nextLandscape !== this.isLandscape) {
          this.isLandscape = nextLandscape;
        }
      }
    })
  }
}
