// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  AppearanceMode,
  ParticipantUiState
} from 'core_model';
import { KernelTrackSource } from 'core_kernel';
import {
  AvatarCircle,
  COHAVORA_THEME_MODE_KEY,
  CohavoraTestTags,
  DraggableFloatingContainer,
  paletteForMode
} from 'core_designsystem';
import { NativeVideoXComponent } from 'core_media';

@Component
export struct DraggableSpeakerPip {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Prop roomHandle: number = 0;
  @Prop participantIdentity: string = '';
  @Prop displayName: string = '';
  @Prop faceUrl: string = '';
  @Prop trackSid: string = '';
  @Prop cameraEnabled: boolean = false;
  @Prop micMuted: boolean = false;
  @Prop isLocal: boolean = false;
  @Prop mirrorHorizontal: boolean = true;
  @Prop isSecure: boolean = false;
  @Prop collapsed: boolean = false;

  onToggleCollapsed: () => void = () => {};
  onFocusSpeaker: (identity: string) => void = (_id: string) => {};

  @Builder
  private renderPipBody() {
    if (this.collapsed) {
      Row({ space: 6 }) {
        Circle()
          .width(8)
          .height(8)
          .fill(this.micMuted ? '#FFEF4444' : '#FF2DD4BF')
        Text(this.displayName.length > 0 ? this.displayName : 'PIP')
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor('#FFFFFFFF')
          .maxLines(1)
          .constraintSize({ maxWidth: 68 })
      }
      .id(CohavoraTestTags.MEETING_SPEAKER_PIP_COLLAPSED)
      .width(104)
      .height(40)
      .padding({ left: 10, right: 10 })
      .justifyContent(FlexAlign.Center)
      .borderRadius(20)
      .backgroundColor('#E6131B28')
      .border({ width: 1, color: '#38FFFFFF' })
      .shadow({ radius: 12, color: '#55000000', offsetX: 0, offsetY: 4 })
      .onClick(() => {
        this.onToggleCollapsed();
      })
    } else {
      Stack({ alignContent: Alignment.Bottom }) {
        if (this.cameraEnabled && this.roomHandle > 0 && this.participantIdentity.length > 0) {
          NativeVideoXComponent({
            roomHandle: this.roomHandle,
            participantIdentity: this.participantIdentity,
            trackSid: this.trackSid,
            trackSource: KernelTrackSource.CAMERA,
            isLocalCamera: this.isLocal,
            surfaceComponentId: `cohavora_pip_${this.participantIdentity}`,
            mirrorHorizontal: this.mirrorHorizontal,
            isSecure: this.isSecure,
            placeholderColor: '#FF131B28'
          })
          .width('100%')
          .height('100%')
        } else {
          Column() {
            AvatarCircle({
              displayName: this.displayName,
              imageUrl: this.faceUrl,
              sizeVp: 46,
              highlighted: !this.micMuted
            })
          }
          .width('100%')
          .height('100%')
          .justifyContent(FlexAlign.Center)
          .backgroundColor('#FF141D2B')
        }

        // Collapse button top-right
        Button('−')
          .width(24)
          .height(24)
          .fontSize(12)
          .fontColor('#FFFFFFFF')
          .backgroundColor('#88000000')
          .borderRadius(12)
          .padding(0)
          .position({ x: 80, y: 6 })
          .onClick(() => {
            this.onToggleCollapsed();
          })

        // Name & mic indicator pill bottom
        Row({ space: 4 }) {
          Circle()
            .width(6)
            .height(6)
            .fill(this.micMuted ? '#FFEF4444' : paletteForMode(this.themeMode).success)
          Text(this.displayName)
            .fontSize(10)
            .fontColor('#FFFFFFFF')
            .maxLines(1)
            .layoutWeight(1)
        }
        .width('100%')
        .padding({ left: 8, right: 8, top: 5, bottom: 5 })
        .backgroundColor('#990B111A')
      }
      .id(CohavoraTestTags.MEETING_SPEAKER_PIP)
      .width(110)
      .height(154)
      .borderRadius(16)
      .clip(true)
      .border({ width: 1.5, color: '#442DD4BF' })
      .shadow({ radius: 14, color: '#66000000', offsetX: 0, offsetY: 5 })
      .onClick(() => {
        if (this.participantIdentity.length > 0) {
          this.onFocusSpeaker(this.participantIdentity);
        }
      })
    }
  }

  build() {
    DraggableFloatingContainer({
      cardWidth: this.collapsed ? 104 : 110,
      cardHeight: this.collapsed ? 40 : 154,
      edgeMargin: 12,
      startRight: true,
      startBottom: false,
      content: () => {
        this.renderPipBody();
      }
    })
  }
}

export function resolvePipSpeaker(
  participants: Array<ParticipantUiState>,
  localIdentity: string,
  pinnedParticipantId: string,
  activeShareParticipantId: string
): ParticipantUiState | null {
  if (participants.length === 0) {
    return null;
  }
  for (let i = 0; i < participants.length; i++) {
    const p = participants[i];
    if (p.isSpeaking && p.identity !== activeShareParticipantId) {
      return p;
    }
  }
  if (pinnedParticipantId.length > 0) {
    for (let i = 0; i < participants.length; i++) {
      if (participants[i].identity === pinnedParticipantId) {
        return participants[i];
      }
    }
  }
  for (let i = 0; i < participants.length; i++) {
    if (participants[i].identity === localIdentity) {
      return participants[i];
    }
  }
  return participants[0];
}
