// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  AppearanceMode,
  CopilotMessageUi,
  CopilotPendingActionUi
} from 'core_model';
import {
  StatusBadgePillV2,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';
import { MeetingStrings } from '../MeetingStrings';

@ReusableV2
@ComponentV2
export struct CopilotMessageDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param msgId: string = '';
  @Param role: string = 'assistant';
  @Param content: string = '';
  @Param hasPending: boolean = false;
  @Param actionId: string = '';
  @Param actionPreview: string = '';
  @Param actionStatus: string = 'pending';
  @Param actionResultText: string = '';
  @Event onConfirmAction: (actionId: string) => void = (_id: string) => {};
  @Event onRejectAction: (actionId: string) => void = (_id: string) => {};

  build() {
    Column({ space: 8 }) {
      Row({ space: 6 }) {
        Text(
          this.role === 'user'
            ? MeetingStrings.copilotUserLabel()
            : (this.role === 'error' ? MeetingStrings.copilotErrorLabel() : MeetingStrings.copilotAssistantLabel())
        )
          .fontSize(11)
          .fontWeight(FontWeight.Bold)
          .fontColor(
            this.role === 'error'
              ? paletteForMode(this.themeMode).danger
              : (this.role === 'user'
                  ? paletteForMode(this.themeMode).textSub
                  : paletteForMode(this.themeMode).accent)
          )
        Blank()
      }
      .width('100%')

      if (this.content.length > 0) {
        Text(this.content)
          .fontSize(13)
          .lineHeight(19)
          .fontColor(
            this.role === 'error'
              ? paletteForMode(this.themeMode).danger
              : paletteForMode(this.themeMode).text
          )
          .width('100%')
      }

      if (this.hasPending && this.actionId.length > 0) {
        Column({ space: 8 }) {
          Row({ space: 6 }) {
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: MeetingStrings.copilotActionStatusLabel(this.actionStatus),
              tone: this.actionStatus === 'executed'
                ? StatusBadgeTone.SUCCESS
                : (this.actionStatus === 'rejected' || this.actionStatus === 'failed'
                    ? StatusBadgeTone.DANGER
                    : StatusBadgeTone.WARNING)
            })
            Text(this.actionPreview)
              .fontSize(12.5)
              .fontWeight(FontWeight.Medium)
              .fontColor(paletteForMode(this.themeMode).text)
              .layoutWeight(1)
          }
          .width('100%')

          if (this.actionStatus === 'pending') {
            Row({ space: 8 }) {
              Button(MeetingStrings.copilotConfirmBtn())
                .layoutWeight(1)
                .height(32)
                .fontSize(12)
                .fontColor(paletteForMode(this.themeMode).onAccent)
                .backgroundColor(paletteForMode(this.themeMode).accent)
                .borderRadius(999)
                .onClick(() => {
                  this.onConfirmAction(this.actionId);
                })

              Button(MeetingStrings.copilotRejectBtn())
                .layoutWeight(1)
                .height(32)
                .fontSize(12)
                .fontColor(paletteForMode(this.themeMode).text)
                .backgroundColor(paletteForMode(this.themeMode).surface)
                .border({ width: 1, color: paletteForMode(this.themeMode).border })
                .borderRadius(999)
                .onClick(() => {
                  this.onRejectAction(this.actionId);
                })
            }
            .width('100%')
          } else if (this.actionResultText.length > 0) {
            Text(this.actionResultText)
              .fontSize(11.5)
              .fontColor(paletteForMode(this.themeMode).textSub)
              .width('100%')
          }
        }
        .width('100%')
        .padding(10)
        .borderRadius(12)
        .backgroundColor(paletteForMode(this.themeMode).surfaceTonal)
      }
    }
    .width('100%')
    .padding(12)
    .borderRadius(14)
    .backgroundColor(
      this.role === 'user'
        ? paletteForMode(this.themeMode).accentSoft
        : paletteForMode(this.themeMode).surfaceAlt
    )
  }
}

export function sameCopilotMessageRow(a: CopilotMessageUi, b: CopilotMessageUi): boolean {
  const pa: CopilotPendingActionUi | undefined = a.pendingAction;
  const pb: CopilotPendingActionUi | undefined = b.pendingAction;
  return a.id === b.id &&
    a.role === b.role &&
    a.content === b.content &&
    (pa !== undefined ? pa.id : '') === (pb !== undefined ? pb.id : '') &&
    (pa !== undefined ? pa.status : '') === (pb !== undefined ? pb.status : '') &&
    (pa !== undefined ? pa.resultText : '') === (pb !== undefined ? pb.resultText : '');
}
