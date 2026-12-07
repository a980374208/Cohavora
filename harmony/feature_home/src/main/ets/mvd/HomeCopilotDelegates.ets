// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  AppearanceMode,
  AppLocale,
  CopilotMessageUi,
  CopilotPendingActionUi,
  SavedMeetingMinutesItem
} from 'core_model';
import {
  CopilotMarkdownText,
  StatusBadgePillV2,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';
import { HomeStrings } from '../HomeStrings';

export function copilotMessageKey(item: CopilotMessageUi): string {
  const act: CopilotPendingActionUi | undefined = item.pendingAction;
  const st: string = act !== undefined ? act.status : 'none';
  const multiLen: number = item.pendingActions !== undefined ? item.pendingActions.length : 0;
  const thinkingLen: number = item.thinking !== undefined ? item.thinking.length : 0;
  const stepsLen: number = item.toolSteps !== undefined ? item.toolSteps.length : 0;
  const streamTag: string = item.streaming === true ? '1' : '0';
  return `${item.id}_${item.content.length}_${thinkingLen}_${stepsLen}_${multiLen}_${st}_${streamTag}`;
}

export function sameHomeCopilotMessage(a: CopilotMessageUi, b: CopilotMessageUi): boolean {
  const pa: CopilotPendingActionUi | undefined = a.pendingAction;
  const pb: CopilotPendingActionUi | undefined = b.pendingAction;
  const aSteps: number = a.toolSteps !== undefined ? a.toolSteps.length : 0;
  const bSteps: number = b.toolSteps !== undefined ? b.toolSteps.length : 0;
  const aMulti: number = a.pendingActions !== undefined ? a.pendingActions.length : 0;
  const bMulti: number = b.pendingActions !== undefined ? b.pendingActions.length : 0;
  return a.id === b.id &&
    a.role === b.role &&
    a.content === b.content &&
    (a.thinking ?? '') === (b.thinking ?? '') &&
    (a.streaming === true) === (b.streaming === true) &&
    (a.canceled === true) === (b.canceled === true) &&
    aSteps === bSteps &&
    aMulti === bMulti &&
    (pa !== undefined ? pa.id : '') === (pb !== undefined ? pb.id : '') &&
    (pa !== undefined ? pa.status : '') === (pb !== undefined ? pb.status : '') &&
    (pa !== undefined ? pa.resultText : '') === (pb !== undefined ? pb.resultText : '');
}

export function savedMinutesKey(item: SavedMeetingMinutesItem): string {
  return `${item.id}_${item.createdAtMs}_${item.markdown.length}`;
}

export function sameSavedMinutesItem(a: SavedMeetingMinutesItem, b: SavedMeetingMinutesItem): boolean {
  return a.id === b.id && a.createdAtMs === b.createdAtMs && a.markdown === b.markdown;
}

@ReusableV2
@ComponentV2
export struct HomeCopilotMessageDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param appLangCode: string = 'zh';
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

  private statusLabel(): string {
    if (this.actionStatus === 'confirmed') {
      return HomeStrings.tr('copilot_status_confirmed', this.appLangCode);
    }
    if (this.actionStatus === 'executed') {
      return HomeStrings.tr('copilot_status_executed', this.appLangCode);
    }
    if (this.actionStatus === 'rejected') {
      return HomeStrings.tr('copilot_status_rejected', this.appLangCode);
    }
    if (this.actionStatus === 'failed') {
      return HomeStrings.tr('copilot_status_failed', this.appLangCode);
    }
    return HomeStrings.tr('copilot_status_pending', this.appLangCode);
  }

  build() {
    Column({ space: 8 }) {
      Text(
        this.role === 'user'
          ? HomeStrings.tr('copilot_user_label', this.appLangCode)
          : (this.role === 'error'
              ? HomeStrings.tr('copilot_error_label', this.appLangCode)
              : HomeStrings.tr('copilot_assistant_label', this.appLangCode))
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
        .width('100%')

      if (this.content.length > 0) {
        if (this.role === 'user') {
          Text(this.content)
            .fontSize(13)
            .lineHeight(19)
            .fontColor(paletteForMode(this.themeMode).text)
            .width('100%')
        } else {
          CopilotMarkdownText({
            themeMode: this.themeMode,
            appLangCode: this.appLangCode,
            markdown: this.content,
            textColor: this.role === 'error'
              ? paletteForMode(this.themeMode).danger
              : paletteForMode(this.themeMode).text,
            baseFontSize: 13,
            baseLineHeight: 19
          })
        }
      }

      if (this.hasPending && this.actionId.length > 0) {
        Column({ space: 8 }) {
          Row({ space: 6 }) {
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: this.statusLabel(),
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
              Button(HomeStrings.tr('copilot_confirm_btn', this.appLangCode))
                .layoutWeight(1)
                .height(32)
                .fontSize(12)
                .fontColor(paletteForMode(this.themeMode).onAccent)
                .backgroundColor(paletteForMode(this.themeMode).accent)
                .borderRadius(999)
                .onClick(() => {
                  this.onConfirmAction(this.actionId);
                })

              Button(HomeStrings.tr('copilot_reject_btn', this.appLangCode))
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

@ReusableV2
@ComponentV2
export struct HomeMinutesHistoryDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param itemId: string = '';
  @Param meetingTitle: string = '';
  @Param createdAtMs: number = 0;
  @Param summary: string = '';
  @Param source: string = 'native_c_extractor';
  @Event onOpenDetail: (itemId: string) => void = (_id: string) => {};

  build() {
    Column({ space: 6 }) {
      Row({ space: 8 }) {
        Text(this.meetingTitle.length > 0 ? this.meetingTitle : 'Cohavora')
          .fontSize(14)
          .fontWeight(FontWeight.Bold)
          .fontColor(paletteForMode(this.themeMode).text)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
          .layoutWeight(1)

        StatusBadgePillV2({
          themeMode: this.themeMode,
          text: this.source === 'llm_enhanced' ? 'AI' : 'Local',
          tone: this.source === 'llm_enhanced' ? StatusBadgeTone.ACCENT : StatusBadgeTone.NEUTRAL
        })
      }
      .width('100%')

      Text(AppLocale.formatMonthDayTime(this.createdAtMs))
        .fontSize(11)
        .fontColor(paletteForMode(this.themeMode).textMuted)
        .width('100%')

      Text(this.summary)
        .fontSize(12.5)
        .maxLines(2)
        .textOverflow({ overflow: TextOverflow.Ellipsis })
        .fontColor(paletteForMode(this.themeMode).textSub)
        .width('100%')
    }
    .width('100%')
    .padding(14)
    .borderRadius(14)
    .backgroundColor(paletteForMode(this.themeMode).surface)
    .border({ width: 1, color: paletteForMode(this.themeMode).border })
    .onClick(() => {
      this.onOpenDetail(this.itemId);
    })
  }
}
