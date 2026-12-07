// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  AppearanceMode,
  ParticipantRole,
  ParticipantUiState
} from 'core_model';
import {
  AvatarCircleV2,
  StatusBadgePillV2,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';
import { MeetingStrings } from '../MeetingStrings';

@ReusableV2
@ComponentV2
export struct ParticipantRowDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param identity: string = '';
  @Param displayName: string = '';
  @Param faceUrl: string = '';
  @Param role: ParticipantRole = ParticipantRole.ATTENDEE;
  @Param isLocal: boolean = false;
  @Param isSpeaking: boolean = false;
  @Param micMuted: boolean = true;
  @Param cameraEnabled: boolean = false;
  @Param screenShareEnabled: boolean = false;
  @Param handRaised: boolean = false;
  @Param localIsHost: boolean = false;

  @Event onMuteParticipant: (identity: string) => void = (_id: string) => {};
  @Event onSpotlightParticipant: (identity: string) => void = (_id: string) => {};
  @Event onRemoveParticipant: (identity: string) => void = (_id: string) => {};

  build() {
    Row({ space: 10 }) {
      AvatarCircleV2({
        themeMode: this.themeMode,
        displayName: this.displayName,
        imageUrl: this.faceUrl,
        sizeVp: 40,
        highlighted: this.isSpeaking
      })

      Column({ space: 4 }) {
        Row({ space: 6 }) {
          Text(this.displayName)
            .fontSize(14)
            .fontWeight(FontWeight.Medium)
            .fontColor(paletteForMode(this.themeMode).text)
            .maxLines(1)
            .constraintSize({ maxWidth: 160 })

          if (this.isLocal) {
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: MeetingStrings.youBadge(),
              tone: StatusBadgeTone.ACCENT
            })
          }
          if (this.role === ParticipantRole.HOST) {
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: MeetingStrings.hostBadge(),
              tone: StatusBadgeTone.WARNING
            })
          }
          if (this.handRaised) {
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: MeetingStrings.handRaisedBadge(),
              tone: StatusBadgeTone.SUCCESS
            })
          }
        }

        Row({ space: 8 }) {
          Text(this.micMuted ? MeetingStrings.muted() : MeetingStrings.unmuted())
            .fontSize(11)
            .fontColor(this.micMuted ? paletteForMode(this.themeMode).textMuted : paletteForMode(this.themeMode).success)
          Text(this.cameraEnabled ? MeetingStrings.camera() : '—')
            .fontSize(11)
            .fontColor(paletteForMode(this.themeMode).textSub)
          if (this.screenShareEnabled) {
            Text(MeetingStrings.sharing())
              .fontSize(11)
              .fontColor(paletteForMode(this.themeMode).accent)
          }
        }
      }
      .alignItems(HorizontalAlign.Start)
      .layoutWeight(1)

      if (this.localIsHost && !this.isLocal) {
        Row({ space: 6 }) {
          Button(MeetingStrings.muteOne())
            .height(28)
            .fontSize(11)
            .fontColor(paletteForMode(this.themeMode).text)
            .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
            .borderRadius(10)
            .padding({ left: 8, right: 8 })
            .onClick(() => {
              this.onMuteParticipant(this.identity);
            })

          Button(MeetingStrings.spotlightOne())
            .height(28)
            .fontSize(11)
            .fontColor(paletteForMode(this.themeMode).accent)
            .backgroundColor(paletteForMode(this.themeMode).accentSoft)
            .borderRadius(10)
            .padding({ left: 8, right: 8 })
            .onClick(() => {
              this.onSpotlightParticipant(this.identity);
            })

          Button(MeetingStrings.removeOne())
            .height(28)
            .fontSize(11)
            .fontColor(paletteForMode(this.themeMode).danger)
            .backgroundColor(paletteForMode(this.themeMode).dangerSoft)
            .borderRadius(10)
            .padding({ left: 8, right: 8 })
            .onClick(() => {
              this.onRemoveParticipant(this.identity);
            })
        }
      }
    }
    .width('100%')
    .padding({ left: 12, right: 12, top: 10, bottom: 10 })
    .borderRadius(14)
    .backgroundColor(paletteForMode(this.themeMode).surfaceAlt)
  }
}

export function sameParticipantRow(a: ParticipantUiState, b: ParticipantUiState): boolean {
  return a.identity === b.identity &&
    a.displayName === b.displayName &&
    a.role === b.role &&
    a.isSpeaking === b.isSpeaking &&
    a.micMuted === b.micMuted &&
    a.cameraEnabled === b.cameraEnabled &&
    a.screenShareEnabled === b.screenShareEnabled &&
    a.handRaised === b.handRaised;
}
