// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppearanceMode, AppLocale, SavedMeetingMinutesItem } from 'core_model';
import {
  StatusBadgePillV2,
  StatusBadgeTone,
  cardGlass,
  effectiveGlassBorder,
  paletteForMode
} from 'core_designsystem';

export function savedMinutesKey(item: SavedMeetingMinutesItem): string {
  return `${item.id}_${item.createdAtMs}_${item.markdown.length}`;
}

export function sameSavedMinutesItem(a: SavedMeetingMinutesItem, b: SavedMeetingMinutesItem): boolean {
  return a.id === b.id && a.createdAtMs === b.createdAtMs && a.markdown === b.markdown;
}

@ReusableV2
@ComponentV2
export struct HomeMinutesHistoryDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param effectMode: string = 'nebula';
  @Param panelOpacityDelta: number = 0;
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
    .backgroundColor(cardGlass(paletteForMode(this.themeMode), this.effectMode, this.panelOpacityDelta))
    .border({ width: 1, color: effectiveGlassBorder(paletteForMode(this.themeMode), this.effectMode) })
    .onClick(() => {
      this.onOpenDetail(this.itemId);
    })
  }
}
