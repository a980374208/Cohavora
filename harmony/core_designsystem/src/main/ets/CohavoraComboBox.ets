// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppearanceMode, buildRepeatVirtualScrollOptions } from 'core_model';
import { CohavoraPalette, paletteForMode } from './CohavoraTheme';
import { StatusBadgeTone } from './CohavoraComponents';

export interface CohavoraComboOptionItem {
  id: string;
  title: string;
  subtitle: string;
  selected: boolean;
  badgeText: string;
  badgeTone: StatusBadgeTone;
  testTag?: string;
}

function createPlaceholderChoiceOption(): CohavoraComboOptionItem {
  return {
    id: '',
    title: '',
    subtitle: '',
    selected: false,
    badgeText: '',
    badgeTone: StatusBadgeTone.NEUTRAL,
    testTag: ''
  };
}

@ReusableV2
@ComponentV2
struct ComboOptionDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param item: CohavoraComboOptionItem = createPlaceholderChoiceOption();
  @Event onChoose: (id: string) => void = (_id: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 8 }) {
      Column({ space: 2 }) {
        Text(this.item.title)
          .fontSize(13)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.item.selected ? this.palette().accent : this.palette().text)
          .width('100%')
        if (this.item.subtitle.length > 0) {
          Text(this.item.subtitle)
            .fontSize(11)
            .fontColor(this.palette().textSub)
            .maxLines(3)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .width('100%')
        }
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)

      if (this.item.selected) {
        Text('✓')
          .fontSize(14)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().accent)
      }
    }
    .id(this.item.testTag ?? '')
    .width('100%')
    .padding({ left: 10, right: 10, top: 9, bottom: 9 })
    .borderRadius(10)
    .backgroundColor(this.item.selected ? this.palette().accentSoft : 'transparent')
    .alignItems(VerticalAlign.Center)
    .onClick(() => {
      this.onChoose(this.item.id);
    })
  }
}

@ComponentV2
export struct CohavoraComboBox {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param selectedTitle: string = '';
  @Param selectedSubtitle: string = '';
  @Param items: Array<CohavoraComboOptionItem> = [];
  @Param triggerTag: string = '';
  @Param maxMenuHeightVp: number = 360;
  @Event onChoose: (id: string) => void = (_id: string) => {};

  @Local private menuOpen: boolean = false;
  @Local private triggerWidthVp: number = 0;

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  @Builder
  private renderDropdownMenu() {
    Column() {
      List({ space: 4 }) {
        Repeat<CohavoraComboOptionItem>(this.items)
          .each((ri: RepeatItem<CohavoraComboOptionItem>) => {
            ListItem() {
              ComboOptionDelegate({
                themeMode: this.themeMode,
                item: ri.item,
                onChoose: (id: string) => {
                  this.menuOpen = false;
                  this.onChoose(id);
                }
              })
            }
          })
          .key((item: CohavoraComboOptionItem) =>
            `${item.id}_${item.selected}_${item.title}_${item.subtitle}`
          )
          .virtualScroll(buildRepeatVirtualScrollOptions(this.items.length, true))
      }
      .width('100%')
      .constraintSize({ maxHeight: this.maxMenuHeightVp })
      .scrollBar(BarState.Auto)
      .edgeEffect(EdgeEffect.Spring)
    }
    .width(this.triggerWidthVp >= 160 ? this.triggerWidthVp : 280)
    .padding(6)
    .borderRadius(14)
    .backgroundColor(this.palette().surface)
    .border({ width: 1, color: this.palette().border })
  }

  build() {
    Row({ space: 8 }) {
      Column({ space: 2 }) {
        Text(this.selectedTitle)
          .fontSize(13.5)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().text)
          .width('100%')
        if (this.selectedSubtitle.length > 0) {
          Text(this.selectedSubtitle)
            .fontSize(11.5)
            .fontColor(this.palette().textSub)
            .width('100%')
        }
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)

      Text(this.menuOpen ? '▴' : '▾')
        .fontSize(14)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.menuOpen ? this.palette().accent : this.palette().textSub)
    }
    .id(this.triggerTag)
    .width('100%')
    .padding({ left: 12, right: 12, top: 10, bottom: 10 })
    .borderRadius(12)
    .backgroundColor(this.menuOpen ? this.palette().accentSoft : this.palette().surfaceAlt)
    .border({
      width: this.menuOpen ? 1.5 : 1,
      color: this.menuOpen ? this.palette().accent : this.palette().border
    })
    .alignItems(VerticalAlign.Center)
    .onAreaChange((_oldValue: Area, newValue: Area) => {
      const w: number = Number(newValue.width);
      if (w > 0 && Math.abs(w - this.triggerWidthVp) > 1) {
        this.triggerWidthVp = w;
      }
    })
    .onClick(() => {
      this.menuOpen = !this.menuOpen;
    })
    .bindMenu(this.menuOpen, this.renderDropdownMenu(), {
      placement: Placement.BottomLeft,
      offset: { x: 0, y: 4 },
      enableArrow: false,
      borderRadius: 14,
      backgroundColor: this.palette().surface,
      backgroundBlurStyle: BlurStyle.NONE,
      onDisappear: () => {
        this.menuOpen = false;
      }
    })
  }
}
