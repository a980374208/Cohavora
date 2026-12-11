// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { deviceInfo } from '@kit.BasicServicesKit';
import {
  AppearanceMode,
  AppLocale,
  AppStrings
} from 'core_model';
import {
  COHAVORA_THEME_MODE_KEY,
  CohavoraOutlineButton,
  CohavoraPrimaryButton,
  CohavoraSwitchRow,
  CohavoraTestTags,
  DraggableFloatingContainer,
  StatusBadgePill,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';
import {
  OhosScreenShareManager,
  ScreenShareOptions,
  resolveSharePresetOptions
} from 'core_media';
import { ShareStrings } from './ShareStrings';

export interface ShareProtectionOptions {
  captureSystemAudio: boolean;
  privacyMode: boolean;
  callProtection: boolean;
  floatingBar: boolean;
  highClarity: boolean;
  skipPromptNextTime: boolean;
}

export function createDefaultShareProtectionOptions(): ShareProtectionOptions {
  return {
    captureSystemAudio: false,
    privacyMode: true,
    callProtection: true,
    floatingBar: true,
    highClarity: true,
    skipPromptNextTime: false
  };
}

export function copyShareProtectionOptions(src: ShareProtectionOptions): ShareProtectionOptions {
  return {
    captureSystemAudio: src.captureSystemAudio,
    privacyMode: src.privacyMode,
    callProtection: src.callProtection,
    floatingBar: src.floatingBar,
    highClarity: src.highClarity,
    skipPromptNextTime: src.skipPromptNextTime
  };
}

export function toMediaShareOptions(opts: ShareProtectionOptions): ScreenShareOptions {
  return resolveSharePresetOptions(
    opts.highClarity,
    opts.captureSystemAudio,
    opts.privacyMode
  );
}

@Component
export struct ScreenShareProtectionSheet {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Prop options: ShareProtectionOptions = createDefaultShareProtectionOptions();
  @State overlayHint: string = '';

  onOptionsChange: (next: ShareProtectionOptions) => void = (_n: ShareProtectionOptions) => {};
  onStartShare: (next: ShareProtectionOptions) => void = (_n: ShareProtectionOptions) => {};
  onDismiss: () => void = () => {};

  private updateField(
    audio: boolean,
    privacy: boolean,
    callProtect: boolean,
    floating: boolean,
    highClarity: boolean,
    skipPrompt: boolean
  ): void {
    const next: ShareProtectionOptions = {
      captureSystemAudio: audio,
      privacyMode: privacy,
      callProtection: callProtect,
      floatingBar: floating,
      highClarity: highClarity,
      skipPromptNextTime: skipPrompt
    };
    this.onOptionsChange(next);
  }

  build() {
    Column({ space: 14 }) {
      Row({ space: 12 }) {
        Column({ space: 4 }) {
          Text(ShareStrings.protectSheetTitle())
            .fontSize(18)
            .fontWeight(FontWeight.Bold)
            .fontColor(paletteForMode(this.themeMode).text)
          Text(ShareStrings.protectSheetSubtitle())
            .fontSize(12)
            .fontColor(paletteForMode(this.themeMode).textSub)
            .maxLines(2)
        }
        .alignItems(HorizontalAlign.Start)
        .layoutWeight(1)

        Button(ShareStrings.close())
          .id(CohavoraTestTags.SHARE_PROTECT_CLOSE_BTN)
          .height(34)
          .fontSize(12)
          .fontColor(paletteForMode(this.themeMode).textSub)
          .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
          .borderRadius(999)
          .onClick(() => {
            this.onDismiss();
          })
      }
      .width('100%')

      Scroll() {
        Column({ space: 12 }) {
          CohavoraSwitchRow({
            title: ShareStrings.systemAudioTitle(),
            subtitle: ShareStrings.systemAudioDesc(),
            isOn: this.options.captureSystemAudio,
            switchTag: CohavoraTestTags.SHARE_PROTECT_AUDIO_SWITCH,
            onToggle: (v: boolean) => {
              this.updateField(
                v,
                this.options.privacyMode,
                this.options.callProtection,
                this.options.floatingBar,
                this.options.highClarity,
                this.options.skipPromptNextTime
              );
            }
          })

          CohavoraSwitchRow({
            title: ShareStrings.privacyShieldTitle(),
            subtitle: ShareStrings.privacyShieldDesc(),
            isOn: this.options.privacyMode,
            switchTag: CohavoraTestTags.SHARE_PROTECT_PRIVACY_SWITCH,
            onToggle: (v: boolean) => {
              this.updateField(
                this.options.captureSystemAudio,
                v,
                this.options.callProtection,
                this.options.floatingBar,
                this.options.highClarity,
                this.options.skipPromptNextTime
              );
            }
          })

          CohavoraSwitchRow({
            title: ShareStrings.callProtectionTitle(),
            subtitle: ShareStrings.callProtectionDesc(),
            isOn: this.options.callProtection,
            switchTag: CohavoraTestTags.SHARE_PROTECT_CALL_SWITCH,
            onToggle: (v: boolean) => {
              this.updateField(
                this.options.captureSystemAudio,
                this.options.privacyMode,
                v,
                this.options.floatingBar,
                this.options.highClarity,
                this.options.skipPromptNextTime
              );
            }
          })

          CohavoraSwitchRow({
            title: ShareStrings.floatingBarTitle(),
            subtitle: ShareStrings.floatingBarDesc(),
            isOn: this.options.floatingBar,
            switchTag: CohavoraTestTags.SHARE_PROTECT_FLOATING_SWITCH,
            onToggle: (v: boolean) => {
              this.updateField(
                this.options.captureSystemAudio,
                this.options.privacyMode,
                this.options.callProtection,
                v,
                this.options.highClarity,
                this.options.skipPromptNextTime
              );
            }
          })

          Row({ space: 8 }) {
            Button(ShareStrings.floatingPermissionHint())
              .id(CohavoraTestTags.SHARE_PROTECT_OVERLAY_PERM_BTN)
              .layoutWeight(1)
              .height(36)
              .fontSize(12)
              .fontColor(paletteForMode(this.themeMode).accent)
              .backgroundColor(paletteForMode(this.themeMode).accentSoft)
              .borderRadius(12)
              .onClick(() => {
                this.overlayHint = ShareStrings.floatingPermissionChecked();
              })
          }
          .width('100%')

          if (this.overlayHint.length > 0) {
            Text(this.overlayHint)
              .fontSize(11)
              .fontColor(paletteForMode(this.themeMode).success)
              .width('100%')
          }

          Column({ space: 8 }) {
            Text(ShareStrings.qualityPresetTitle())
              .fontSize(13)
              .fontWeight(FontWeight.Medium)
              .fontColor(paletteForMode(this.themeMode).text)
              .width('100%')

            Row({ space: 10 }) {
              Button(ShareStrings.qualitySmooth())
                .id(CohavoraTestTags.SHARE_PROTECT_QUALITY_SMOOTH_BTN)
                .layoutWeight(1)
                .height(38)
                .fontSize(12)
                .fontColor(
                  !this.options.highClarity
                    ? paletteForMode(this.themeMode).onAccent
                    : paletteForMode(this.themeMode).text
                )
                .backgroundColor(
                  !this.options.highClarity
                    ? paletteForMode(this.themeMode).accent
                    : paletteForMode(this.themeMode).surfaceAlt
                )
                .borderRadius(12)
                .onClick(() => {
                  this.updateField(
                    this.options.captureSystemAudio,
                    this.options.privacyMode,
                    this.options.callProtection,
                    this.options.floatingBar,
                    false,
                    this.options.skipPromptNextTime
                  );
                })

              Button(ShareStrings.qualityClarity())
                .id(CohavoraTestTags.SHARE_PROTECT_QUALITY_CLARITY_BTN)
                .layoutWeight(1)
                .height(38)
                .fontSize(12)
                .fontColor(
                  this.options.highClarity
                    ? paletteForMode(this.themeMode).onAccent
                    : paletteForMode(this.themeMode).text
                )
                .backgroundColor(
                  this.options.highClarity
                    ? paletteForMode(this.themeMode).accent
                    : paletteForMode(this.themeMode).surfaceAlt
                )
                .borderRadius(12)
                .onClick(() => {
                  this.updateField(
                    this.options.captureSystemAudio,
                    this.options.privacyMode,
                    this.options.callProtection,
                    this.options.floatingBar,
                    true,
                    this.options.skipPromptNextTime
                  );
                })
            }
            .width('100%')
          }
          .width('100%')
          .padding(12)
          .borderRadius(14)
          .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)

          Row({ space: 8 }) {
            Checkbox({ name: 'skip_share_prompt' })
              .id(CohavoraTestTags.SHARE_PROTECT_SKIP_CHECKBOX)
              .select(this.options.skipPromptNextTime)
              .selectedColor(paletteForMode(this.themeMode).accent)
              .onChange((checked: boolean) => {
                this.updateField(
                  this.options.captureSystemAudio,
                  this.options.privacyMode,
                  this.options.callProtection,
                  this.options.floatingBar,
                  this.options.highClarity,
                  checked
                );
              })
            Text(ShareStrings.skipPromptLabel())
              .fontSize(12)
              .fontColor(paletteForMode(this.themeMode).textSub)
              .layoutWeight(1)
          }
          .width('100%')
          .onClick(() => {
            this.updateField(
              this.options.captureSystemAudio,
              this.options.privacyMode,
              this.options.callProtection,
              this.options.floatingBar,
              this.options.highClarity,
              !this.options.skipPromptNextTime
            );
          })
        }
        .width('100%')
      }
      .layoutWeight(1)
      .scrollBar(BarState.Off)

      if (OhosScreenShareManager.isEmulatorDevice()) {
        Text(AppStrings.get('error_share_emulator_unsupported'))
          .fontSize(12)
          .fontColor(paletteForMode(this.themeMode).warning)
          .width('100%')
          .padding({ left: 12, right: 12, top: 8, bottom: 8 })
          .borderRadius(12)
          .backgroundColor(paletteForMode(this.themeMode).warningSoft)
      }

      CohavoraPrimaryButton({
        label: ShareStrings.startSharing(),
        btnTag: CohavoraTestTags.SHARE_PROTECT_START_BTN,
        onAction: () => {
          this.onStartShare(copyShareProtectionOptions(this.options));
        }
      })
    }
    .id(CohavoraTestTags.SHARE_PROTECT_SHEET)
    .width('100%')
    .height('100%')
    .padding({ left: 18, right: 18, top: 18, bottom: 20 })
    .backgroundColor(paletteForMode(this.themeMode).surface)
  }
}

@Component
export struct ActiveScreenShareSheet {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Prop options: ShareProtectionOptions = createDefaultShareProtectionOptions();
  @Prop isPaused: boolean = false;
  @Prop annotationActive: boolean = false;
  @Prop elapsedMs: number = 0;
  @Prop capturedContentVisible: boolean = true;

  onTogglePause: () => void = () => {};
  onToggleAnnotation: () => void = () => {};
  onOptionsChange: (next: ShareProtectionOptions) => void = (_n: ShareProtectionOptions) => {};
  onSwitchShareSource?: () => void;
  onStopShare: () => void = () => {};

  private updateOpt(
    audio: boolean,
    privacy: boolean,
    callProtect: boolean,
    floating: boolean
  ): void {
    this.onOptionsChange({
      captureSystemAudio: audio,
      privacyMode: privacy,
      callProtection: callProtect,
      floatingBar: floating,
      highClarity: this.options.highClarity,
      skipPromptNextTime: this.options.skipPromptNextTime
    });
  }

  build() {
    Column({ space: 14 }) {
      Row({ space: 10 }) {
        Text(ShareStrings.activeSheetTitle())
          .fontSize(18)
          .fontWeight(FontWeight.Bold)
          .fontColor(paletteForMode(this.themeMode).text)
          .layoutWeight(1)

        StatusBadgePill({
          text: `${this.isPaused ? ShareStrings.statusPaused() : ShareStrings.statusSharing()} · ${AppLocale.formatDurationMs(this.elapsedMs)}`,
          tone: this.isPaused ? StatusBadgeTone.WARNING : StatusBadgeTone.SUCCESS
        })
      }
      .width('100%')

      if (!this.capturedContentVisible && !this.isPaused) {
        Row({ space: 8 }) {
          Circle({ width: 8, height: 8 })
            .fill(paletteForMode(this.themeMode).warning)
          Text(AppStrings.get('share_content_hidden_banner'))
            .fontSize(12)
            .fontWeight(FontWeight.Medium)
            .fontColor(paletteForMode(this.themeMode).warning)
            .layoutWeight(1)
        }
        .width('100%')
        .padding({ left: 12, right: 12, top: 8, bottom: 8 })
        .borderRadius(12)
        .backgroundColor(paletteForMode(this.themeMode).warningSoft)
      }

      Row({ space: 10 }) {
        Button(this.isPaused ? ShareStrings.resumeShare() : ShareStrings.pauseShare())
          .id(CohavoraTestTags.SHARE_ACTIVE_PAUSE_BTN)
          .layoutWeight(1)
          .height(42)
          .fontSize(13)
          .fontWeight(FontWeight.Medium)
          .fontColor(paletteForMode(this.themeMode).text)
          .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
          .borderRadius(14)
          .onClick(() => {
            this.onTogglePause();
          })

        Button(this.annotationActive ? ShareStrings.stopAnnotation() : ShareStrings.startAnnotation())
          .id(CohavoraTestTags.SHARE_ACTIVE_ANNOTATION_BTN)
          .layoutWeight(1)
          .height(42)
          .fontSize(13)
          .fontWeight(FontWeight.Medium)
          .fontColor(
            this.annotationActive
              ? paletteForMode(this.themeMode).onAccent
              : paletteForMode(this.themeMode).accent
          )
          .backgroundColor(
            this.annotationActive
              ? paletteForMode(this.themeMode).accent
              : paletteForMode(this.themeMode).accentSoft
          )
          .borderRadius(14)
          .onClick(() => {
            this.onToggleAnnotation();
          })
      }
      .width('100%')

      Scroll() {
        Column({ space: 8 }) {
          CohavoraSwitchRow({
            title: ShareStrings.systemAudioTitle(),
            subtitle: ShareStrings.systemAudioDesc(),
            isOn: this.options.captureSystemAudio,
            switchTag: CohavoraTestTags.SHARE_ACTIVE_AUDIO_SWITCH,
            onToggle: (v: boolean) => {
              this.updateOpt(v, this.options.privacyMode, this.options.callProtection, this.options.floatingBar);
            }
          })

          CohavoraSwitchRow({
            title: ShareStrings.privacyShieldTitle(),
            subtitle: ShareStrings.privacyShieldDesc(),
            isOn: this.options.privacyMode,
            switchTag: CohavoraTestTags.SHARE_ACTIVE_PRIVACY_SWITCH,
            onToggle: (v: boolean) => {
              this.updateOpt(this.options.captureSystemAudio, v, this.options.callProtection, this.options.floatingBar);
            }
          })

          CohavoraSwitchRow({
            title: ShareStrings.callProtectionTitle(),
            subtitle: ShareStrings.callProtectionDesc(),
            isOn: this.options.callProtection,
            switchTag: CohavoraTestTags.SHARE_ACTIVE_CALL_SWITCH,
            onToggle: (v: boolean) => {
              this.updateOpt(this.options.captureSystemAudio, this.options.privacyMode, v, this.options.floatingBar);
            }
          })

          CohavoraSwitchRow({
            title: ShareStrings.floatingBarTitle(),
            subtitle: ShareStrings.floatingBarDesc(),
            isOn: this.options.floatingBar,
            switchTag: CohavoraTestTags.SHARE_ACTIVE_FLOATING_SWITCH,
            onToggle: (v: boolean) => {
              this.updateOpt(this.options.captureSystemAudio, this.options.privacyMode, this.options.callProtection, v);
            }
          })
        }
        .width('100%')
      }
      .layoutWeight(1)
      .scrollBar(BarState.Off)

      if (deviceInfo.sdkApiVersion >= 22) {
        CohavoraOutlineButton({
          label: ShareStrings.switchShareSource(),
          btnTag: CohavoraTestTags.SHARE_ACTIVE_SWITCH_SOURCE_BTN,
          onAction: () => {
            this.onSwitchShareSource?.();
          }
        })
      }

      CohavoraPrimaryButton({
        label: ShareStrings.stopSharing(),
        danger: true,
        btnTag: CohavoraTestTags.SHARE_ACTIVE_STOP_BTN,
        onAction: () => {
          this.onStopShare();
        }
      })
    }
    .id(CohavoraTestTags.SHARE_ACTIVE_SHEET)
    .width('100%')
    .height('100%')
    .padding({ left: 18, right: 18, top: 18, bottom: 20 })
    .backgroundColor(paletteForMode(this.themeMode).surface)
  }
}

@Component
export struct ShareFloatingOverlayBar {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Prop isPaused: boolean = false;
  @Prop audioEnabled: boolean = true;
  @Prop elapsedMs: number = 0;
  @Prop annotationLabel: string = '';
  @State collapsed: boolean = false;

  onToggleAudio: () => void = () => {};
  onTogglePause: () => void = () => {};
  onOpenAnnotation: () => void = () => {};
  onStopShare: () => void = () => {};

  @Builder
  private renderBarContent() {
    if (this.collapsed) {
      Row({ space: 6 }) {
        Circle()
          .width(8)
          .height(8)
          .fill(this.isPaused ? paletteForMode(this.themeMode).warning : paletteForMode(this.themeMode).success)
        Text(ShareStrings.expand())
          .fontSize(11)
          .fontWeight(FontWeight.Bold)
          .fontColor('#FFFFFFFF')
      }
      .id(CohavoraTestTags.SHARE_BAR_COLLAPSED)
      .width(96)
      .height(40)
      .justifyContent(FlexAlign.Center)
      .borderRadius(20)
      .backgroundColor('#E6121A26')
      .border({ width: 1, color: '#33FFFFFF' })
      .onClick(() => {
        this.collapsed = false;
      })
    } else {
      Row({ space: 6 }) {
        Circle()
          .width(8)
          .height(8)
          .fill(this.isPaused ? paletteForMode(this.themeMode).warning : paletteForMode(this.themeMode).success)

        Text(AppLocale.formatDurationMs(this.elapsedMs))
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor('#FFEAF2F8')

        Button(this.audioEnabled ? ShareStrings.audioOnShort() : ShareStrings.audioOffShort())
          .id(CohavoraTestTags.SHARE_BAR_AUDIO_BTN)
          .height(28)
          .fontSize(10)
          .fontColor('#FFFFFFFF')
          .backgroundColor(this.audioEnabled ? '#FF1B8A72' : '#33FFFFFF')
          .borderRadius(12)
          .padding({ left: 8, right: 8 })
          .onClick(() => {
            this.onToggleAudio();
          })

        Button(this.isPaused ? '▶' : '⏸')
          .height(28)
          .width(28)
          .fontSize(11)
          .fontColor('#FFFFFFFF')
          .backgroundColor('#33FFFFFF')
          .borderRadius(12)
          .padding(0)
          .onClick(() => {
            this.onTogglePause();
          })

        Button(this.annotationLabel)
          .height(28)
          .fontSize(10)
          .fontColor('#FFFFFFFF')
          .backgroundColor('#33FFFFFF')
          .borderRadius(12)
          .padding({ left: 6, right: 6 })
          .onClick(() => { this.onOpenAnnotation(); })

        Button(ShareStrings.stopSharing())
          .id(CohavoraTestTags.SHARE_BAR_STOP_BTN)
          .height(28)
          .fontSize(10)
          .fontColor('#FFFFFFFF')
          .backgroundColor(paletteForMode(this.themeMode).danger)
          .borderRadius(12)
          .padding({ left: 8, right: 8 })
          .onClick(() => {
            this.onStopShare();
          })

        Button('−')
          .id(CohavoraTestTags.SHARE_BAR_COLLAPSE_BTN)
          .height(28)
          .width(28)
          .fontSize(12)
          .fontColor('#FFCBD5E1')
          .backgroundColor('#22FFFFFF')
          .borderRadius(12)
          .padding(0)
          .onClick(() => {
            this.collapsed = true;
          })
      }
      .id(CohavoraTestTags.SHARE_BAR_EXPANDED)
      .width(308)
      .height(44)
      .padding({ left: 10, right: 10 })
      .justifyContent(FlexAlign.SpaceBetween)
      .borderRadius(22)
      .backgroundColor('#EC111824')
      .border({ width: 1, color: '#38FFFFFF' })
      .shadow({ radius: 14, color: '#44000000', offsetX: 0, offsetY: 4 })
    }
  }

  build() {
    DraggableFloatingContainer({
      cardWidth: this.collapsed ? 96 : 308,
      cardHeight: this.collapsed ? 40 : 44,
      edgeMargin: 12,
      startRight: false,
      startBottom: false,
      content: () => {
        this.renderBarContent();
      }
    })
  }
}
