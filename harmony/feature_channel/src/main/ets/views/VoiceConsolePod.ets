// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  APP_LANGUAGE_STORAGE_KEY,
  AppStrings,
  AppearanceMode,
  QosMetricsSnapshot,
  createEmptyQosSnapshot
} from 'core_model';
import {
  COHAVORA_THEME_MODE_KEY,
  CohavoraPalette,
  paletteForMode
} from 'core_designsystem';
import {
  ChannelHangupGlyph,
  ChannelHeadsetGlyph,
  ChannelMicGlyph
} from '../ChannelGlyphs';
import { ChannelStrings } from '../ChannelStrings';
import {
  OOPZ_FLUORESCENT_GREEN,
  OOPZ_FLUORESCENT_GREEN_SOFT,
  OOPZ_LIVE_RED
} from '../ChannelTypes';

/**
 * Sleek floating bottom voice capsule mounted ONLY while connected or connecting to voice:
 * - Compact primary bar: soft live status dot + channel name & RTT subtitle (tap -> Voice Stage)
 *   + circular Mic Mute, Deafen, Expand Tools chevron, and Red Hangup buttons.
 * - Collapsible secondary tools drawer (@State expanded): AI Denoise / Status Float / Link Details,
 *   Screen Share / Camera / Local Record / Audio Route, and VAD / Push-to-Talk controls.
 */
@Component
export struct VoiceConsolePod {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop regionNodeLabel: string = '';
  @Prop voiceConnected: boolean = false;
  @Prop voiceConnecting: boolean = false;
  @Prop activeChannelName: string = '';
  @Prop selfMuted: boolean = false;
  @Prop selfDeafened: boolean = false;
  @Prop pushToTalkMode: boolean = false;
  @Prop pttTransmitting: boolean = false;
  @Prop aiDenoiseActive: boolean = true;
  @Prop statusFloatVisible: boolean = false;
  @Prop screenSharingLocal: boolean = false;
  @Prop showCameraButton: boolean = false;
  @Prop cameraOnLocal: boolean = false;
  @Prop recordingActive: boolean = false;
  @Prop audioRouteLabel: string = 'Speaker';
  @Prop qos: QosMetricsSnapshot = createEmptyQosSnapshot();

  @State private expanded: boolean = false;

  onToggleAiDenoise: () => void = () => {};
  onToggleStatusFloat: () => void = () => {};
  onOpenLinkDetails: () => void = () => {};
  onOpenVoiceStage: () => void = () => {};
  onHangupVoice: () => void = () => {};
  onToggleScreenShare: () => void = () => {};
  onToggleCamera: () => void = () => {};
  onToggleLocalRecord: () => void = () => {};
  onCycleAudioRoute: () => void = () => {};
  onToggleVoiceInputMode: () => void = () => {};
  onPttPressChanged: (transmitting: boolean) => void = (_t: boolean) => {};
  onToggleMicMute: () => void = () => {};
  onToggleDeafen: () => void = () => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private statusDotColorHex(): string {
    if (this.voiceConnecting && !this.voiceConnected) {
      return '#FFF59E0B';
    }
    const rtt: number = Math.round(this.qos.rttMs);
    if (rtt > 180) {
      return OOPZ_LIVE_RED;
    }
    if (rtt > 95) {
      return '#FFF59E0B';
    }
    return OOPZ_FLUORESCENT_GREEN;
  }

  private statusHaloColorHex(): string {
    if (this.voiceConnecting && !this.voiceConnected) {
      return '#2BF59E0B';
    }
    return OOPZ_FLUORESCENT_GREEN_SOFT;
  }

  private resolvedChannelTitle(): string {
    const clean: string = this.activeChannelName.trim();
    if (clean.length > 0) {
      return clean;
    }
    return ChannelStrings.tr('status_connecting', this.appLangCode);
  }

  private resolvedSubtitle(): string {
    if (this.voiceConnecting && !this.voiceConnected) {
      return ChannelStrings.tr('status_connecting', this.appLangCode);
    }
    const region: string = this.regionNodeLabel.trim().length > 0
      ? this.regionNodeLabel.trim().toUpperCase()
      : ChannelStrings.tr('ch_guild_node_default', this.appLangCode);
    const rttText: string = this.qos.rttMs > 0
      ? ChannelStrings.fmt('ch_console_rtt_fmt', this.appLangCode, Math.round(this.qos.rttMs))
      : ChannelStrings.tr('ch_console_rtt_idle', this.appLangCode);
    return `${region} · ${rttText}`;
  }

  build() {
    Column({ space: 8 }) {
      // Primary compact capsule bar
      Row({ space: 6 }) {
        Row({ space: 8 }) {
          Stack({ alignContent: Alignment.Center }) {
            Circle({ width: 16, height: 16 })
              .fill(this.statusHaloColorHex())
              .accessibilityLevel('no')
            Circle({ width: 8, height: 8 })
              .fill(this.statusDotColorHex())
              .accessibilityLevel('no')
          }
          .width(16)
          .height(16)

          Column({ space: 1 }) {
            Text(this.resolvedChannelTitle())
              .fontSize(12.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })

            Text(this.resolvedSubtitle())
              .fontSize(10)
              .fontColor(this.palette().textMuted)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
          }
          .layoutWeight(1)
          .alignItems(HorizontalAlign.Start)
        }
        .layoutWeight(1)
        .alignItems(VerticalAlign.Center)
        .accessibilityText(this.resolvedChannelTitle())
        .onClick(() => {
          if (this.voiceConnected) {
            this.onOpenVoiceStage();
          } else {
            this.expanded = !this.expanded;
          }
        })

        // Circular Mic Mute
        Button() {
          ChannelMicGlyph({
            muted: this.selfMuted || this.selfDeafened,
            colorHex: this.selfMuted || this.selfDeafened ? this.palette().danger : this.palette().text,
            sizeVp: 15
          })
        }
        .width(32)
        .height(32)
        .borderRadius(999)
        .backgroundColor(this.selfMuted || this.selfDeafened ? this.palette().dangerSoft : this.palette().surfaceAlt)
        .accessibilityText(
          ChannelStrings.tr(
            this.selfMuted ? 'ch_console_mic_unmute' : 'ch_console_mic_mute',
            this.appLangCode
          )
        )
        .onClick(() => {
          this.onToggleMicMute();
        })

        // Circular Deafen
        Button() {
          ChannelHeadsetGlyph({
            deafened: this.selfDeafened,
            colorHex: this.selfDeafened ? this.palette().danger : this.palette().textSub,
            sizeVp: 15
          })
        }
        .width(32)
        .height(32)
        .borderRadius(999)
        .backgroundColor(this.selfDeafened ? this.palette().dangerSoft : this.palette().surfaceAlt)
        .accessibilityText(
          ChannelStrings.tr(
            this.selfDeafened ? 'ch_console_deafen_off' : 'ch_console_deafen_on',
            this.appLangCode
          )
        )
        .onClick(() => {
          this.onToggleDeafen();
        })

        // Circular Expand Tools Chevron
        Button() {
          SymbolGlyph(this.expanded ? $r('sys.symbol.chevron_down') : $r('sys.symbol.chevron_up'))
            .fontSize(14)
            .fontColor([this.palette().textSub])
            .accessibilityLevel('no')
        }
        .width(32)
        .height(32)
        .borderRadius(999)
        .backgroundColor(this.palette().surfaceAlt)
        .accessibilityText(ChannelStrings.tr('a11y_btn_more', this.appLangCode))
        .onClick(() => {
          this.expanded = !this.expanded;
        })

        // Circular Hangup
        Button() {
          ChannelHangupGlyph({ colorHex: OOPZ_LIVE_RED, sizeVp: 14 })
        }
        .width(32)
        .height(32)
        .borderRadius(999)
        .backgroundColor(this.palette().dangerSoft)
        .accessibilityText(ChannelStrings.tr('ch_console_hangup', this.appLangCode))
        .onClick(() => {
          this.expanded = false;
          this.onHangupVoice();
        })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      // Expandable secondary drawer for AI Denoise / Status Float / Screen Share / Camera / Local Record / Audio Route / PTT
      if (this.expanded) {
        Divider().color(this.palette().border)

        Column({ space: 7 }) {
          // Row 1: AI Denoise / Status Float / Link Details
          Row({ space: 5 }) {
            Button(ChannelStrings.tr('ch_console_ai_denoise', this.appLangCode))
              .height(26)
              .fontSize(10)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.aiDenoiseActive ? OOPZ_FLUORESCENT_GREEN : this.palette().textSub)
              .backgroundColor(this.aiDenoiseActive ? OOPZ_FLUORESCENT_GREEN_SOFT : this.palette().surfaceAlt)
              .borderRadius(8)
              .padding({ left: 6, right: 6 })
              .layoutWeight(1)
              .onClick(() => {
                this.onToggleAiDenoise();
              })

            Button(ChannelStrings.tr('ch_console_status_float', this.appLangCode))
              .height(26)
              .fontSize(10)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.statusFloatVisible ? OOPZ_FLUORESCENT_GREEN : this.palette().textSub)
              .backgroundColor(this.statusFloatVisible ? OOPZ_FLUORESCENT_GREEN_SOFT : this.palette().surfaceAlt)
              .borderRadius(8)
              .padding({ left: 6, right: 6 })
              .layoutWeight(1)
              .onClick(() => {
                this.onToggleStatusFloat();
              })

            Button(ChannelStrings.tr('ch_console_link_details', this.appLangCode))
              .height(26)
              .fontSize(10)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.palette().textSub)
              .backgroundColor(this.palette().surfaceAlt)
              .borderRadius(8)
              .padding({ left: 6, right: 6 })
              .layoutWeight(1)
              .onClick(() => {
                this.onOpenLinkDetails();
              })
          }
          .width('100%')

          // Row 2: Screen Share CTA
          Button() {
            Row({ space: 6 }) {
              SymbolGlyph($r('sys.symbol.screen_share'))
                .fontSize(13.5)
                .fontColor([this.screenSharingLocal ? '#FFFFFFFF' : '#FF052E16'])
                .accessibilityLevel('no')
              Text(
                ChannelStrings.tr(
                  this.screenSharingLocal ? 'ch_console_screen_share_stop' : 'ch_console_screen_share_start',
                  this.appLangCode
                )
              )
                .fontSize(12)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.screenSharingLocal ? '#FFFFFFFF' : '#FF052E16')
            }
            .justifyContent(FlexAlign.Center)
            .alignItems(VerticalAlign.Center)
          }
          .width('100%')
          .height(32)
          .borderRadius(10)
          .backgroundColor(this.screenSharingLocal ? OOPZ_LIVE_RED : OOPZ_FLUORESCENT_GREEN)
          .accessibilityText(
            ChannelStrings.tr(
              this.screenSharingLocal ? 'ch_console_screen_share_stop' : 'ch_console_screen_share_start',
              this.appLangCode
            )
          )
          .onClick(() => {
            this.onToggleScreenShare();
          })

          // Row 3: Camera (optional, hidden by default) / Local Recording / Audio Route
          Row({ space: 5 }) {
            if (this.showCameraButton) {
              Button() {
                Row({ space: 3 }) {
                  SymbolGlyph($r('sys.symbol.video_fill'))
                    .fontSize(12)
                    .fontColor([this.cameraOnLocal ? OOPZ_FLUORESCENT_GREEN : this.palette().textSub])
                    .accessibilityLevel('no')
                  Text(ChannelStrings.tr('ch_console_camera', this.appLangCode))
                    .fontSize(10.5)
                    .fontColor(this.cameraOnLocal ? OOPZ_FLUORESCENT_GREEN : this.palette().textSub)
                    .maxLines(1)
                }
              }
              .height(28)
              .layoutWeight(1)
              .borderRadius(8)
              .backgroundColor(this.cameraOnLocal ? OOPZ_FLUORESCENT_GREEN_SOFT : this.palette().surfaceAlt)
              .accessibilityText(ChannelStrings.tr('ch_console_camera', this.appLangCode))
              .onClick(() => {
                this.onToggleCamera();
              })
            }

            Button() {
              Row({ space: 3 }) {
                SymbolGlyph($r('sys.symbol.record_circle'))
                  .fontSize(12)
                  .fontColor([this.recordingActive ? OOPZ_LIVE_RED : this.palette().textSub])
                  .accessibilityLevel('no')
                Text(
                  ChannelStrings.tr(
                    this.recordingActive ? 'ch_console_recording_active' : 'ch_console_local_record',
                    this.appLangCode
                  )
                )
                  .fontSize(10.5)
                  .fontColor(this.recordingActive ? OOPZ_LIVE_RED : this.palette().textSub)
                  .maxLines(1)
              }
            }
            .height(28)
            .layoutWeight(1)
            .borderRadius(8)
            .backgroundColor(this.recordingActive ? this.palette().dangerSoft : this.palette().surfaceAlt)
            .accessibilityText(ChannelStrings.tr('ch_console_local_record', this.appLangCode))
            .onClick(() => {
              this.onToggleLocalRecord();
            })

            Button() {
              Row({ space: 3 }) {
                SymbolGlyph($r('sys.symbol.speaker_wave_2_fill'))
                  .fontSize(12)
                  .fontColor([this.palette().textSub])
                  .accessibilityLevel('no')
                Text(this.audioRouteLabel)
                  .fontSize(10.5)
                  .fontColor(this.palette().textSub)
                  .maxLines(1)
              }
            }
            .height(28)
            .layoutWeight(1)
            .borderRadius(8)
            .backgroundColor(this.palette().surfaceAlt)
            .accessibilityText(ChannelStrings.tr('ch_console_audio_route', this.appLangCode))
            .onClick(() => {
              this.onCycleAudioRoute();
            })
          }
          .width('100%')

          // Row 4: Voice Input Mode (VAD / PTT) + Hold to Talk
          Row({ space: 6 }) {
            Button(
              ChannelStrings.tr(
                this.pushToTalkMode ? 'ch_console_mode_ptt' : 'ch_console_mode_vad',
                this.appLangCode
              )
            )
              .height(30)
              .fontSize(11)
              .fontWeight(FontWeight.Medium)
              .fontColor(this.pushToTalkMode ? OOPZ_FLUORESCENT_GREEN : this.palette().text)
              .backgroundColor(this.pushToTalkMode ? OOPZ_FLUORESCENT_GREEN_SOFT : this.palette().surfaceAlt)
              .borderRadius(8)
              .layoutWeight(1)
              .onClick(() => {
                this.onToggleVoiceInputMode();
              })

            if (this.pushToTalkMode && this.voiceConnected) {
              Button(
                ChannelStrings.tr(
                  this.pttTransmitting ? 'ch_console_ptt_talking' : 'ch_console_ptt_hold_btn',
                  this.appLangCode
                )
              )
                .height(30)
                .fontSize(10.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.pttTransmitting ? '#FF052E16' : OOPZ_FLUORESCENT_GREEN)
                .backgroundColor(this.pttTransmitting ? OOPZ_FLUORESCENT_GREEN : OOPZ_FLUORESCENT_GREEN_SOFT)
                .borderRadius(8)
                .padding({ left: 10, right: 10 })
                .onTouch((event: TouchEvent) => {
                  if (event.type === TouchType.Down) {
                    this.onPttPressChanged(true);
                  } else if (event.type === TouchType.Up || event.type === TouchType.Cancel) {
                    this.onPttPressChanged(false);
                  }
                })
            }
          }
          .width('100%')
          .alignItems(VerticalAlign.Center)
        }
        .width('100%')
      }
    }
    .padding({ left: 10, right: 10, top: 8, bottom: 8 })
    .margin({ left: 10, right: 10, bottom: 8 })
    .borderRadius(20)
    .backgroundColor(this.palette().surface)
    .border({
      width: 1,
      color: this.palette().border
    })
    .shadow({
      radius: 12,
      color: '#26000000',
      offsetX: 0,
      offsetY: 4
    })
  }
}
