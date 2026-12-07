// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  AiCapabilitySupport,
  AppearanceMode,
  AppLocale,
  AppStrings,
  buildRepeatVirtualScrollOptions
} from 'core_model';
import {
  CohavoraPalette,
  StatusBadgePillV2,
  StatusBadgeTone,
  paletteForMode
} from 'core_designsystem';
import { AudioRouteEndpoint, CrashEvidenceRecord } from 'core_media';
import { SettingsStrings } from './SettingsStrings';
import {
  AiModelOptionItem,
  AiProfileOptionItem,
  AiProviderPresetOptionItem,
  SettingsChoiceOptionItem,
  SettingsSearchEntry,
  createPlaceholderAiModelOption,
  createPlaceholderAudioRouteEndpoint,
  createPlaceholderChoiceOption,
  createPlaceholderCrashEvidence,
  createPlaceholderPresetOption,
  createPlaceholderProfileOption,
  createPlaceholderSearchEntry,
  settingsChoiceOptionKey
} from './SettingsTypes';

@ReusableV2
@ComponentV2
export struct SettingsSearchResultDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param entry: SettingsSearchEntry = createPlaceholderSearchEntry();
  @Event onSelect: (entry: SettingsSearchEntry) => void = (_entry: SettingsSearchEntry) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 10 }) {
      Column({ space: 3 }) {
        Text(this.entry.title)
          .fontSize(14)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
        Text(this.entry.subtitle)
          .fontSize(11.5)
          .fontColor(this.palette().textSub)
          .maxLines(2)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
        Text(this.entry.categoryPath)
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().accent)
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)

      Text('›')
        .fontSize(18)
        .fontColor(this.palette().textMuted)
    }
    .width('100%')
    .padding(12)
    .borderRadius(16)
    .backgroundColor(this.palette().surface)
    .border({ width: 1, color: this.palette().border })
    .alignItems(VerticalAlign.Center)
    .onClick(() => {
      this.onSelect(this.entry);
    })
  }
}

@ReusableV2
@ComponentV2
export struct AiModelItemDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param appLangCode: string = AppStrings.currentLanguageCode();
  @Param item: AiModelOptionItem = createPlaceholderAiModelOption();
  @Event onChoose: (modelId: string) => void = (_id: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private hasCapabilityMetadata(): boolean {
    const v: AiCapabilitySupport | undefined = this.item.visionSupport;
    const r: AiCapabilitySupport | undefined = this.item.reasoningSupport;
    return (
      (v !== undefined && v !== AiCapabilitySupport.UNKNOWN) ||
      (r !== undefined && r !== AiCapabilitySupport.UNKNOWN) ||
      (this.item.subtitle ?? '').length > 0
    );
  }

  build() {
    Row({ space: 8 }) {
      Column({ space: 4 }) {
        Row({ space: 6 }) {
          Text(this.item.modelId)
            .fontSize(13)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.item.selected ? this.palette().accent : this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)
          if ((this.item.badgeText ?? '').length > 0) {
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: this.item.badgeText ?? '',
              tone: this.item.badgeTone ?? StatusBadgeTone.NEUTRAL
            })
          }
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        if (this.hasCapabilityMetadata()) {
          Row({ space: 6 }) {
            if (this.item.visionSupport === AiCapabilitySupport.SUPPORTED) {
              StatusBadgePillV2({
                themeMode: this.themeMode,
                text: SettingsStrings.tr('ai_cap_vision_yes', this.appLangCode),
                tone: StatusBadgeTone.ACCENT
              })
            } else if (this.item.visionSupport === AiCapabilitySupport.UNSUPPORTED) {
              StatusBadgePillV2({
                themeMode: this.themeMode,
                text: SettingsStrings.tr('ai_cap_vision_no', this.appLangCode),
                tone: StatusBadgeTone.NEUTRAL
              })
            }
            if (this.item.reasoningSupport === AiCapabilitySupport.SUPPORTED) {
              StatusBadgePillV2({
                themeMode: this.themeMode,
                text: SettingsStrings.tr('ai_cap_reasoning_yes', this.appLangCode),
                tone: StatusBadgeTone.SUCCESS
              })
            } else if (this.item.reasoningSupport === AiCapabilitySupport.UNSUPPORTED) {
              StatusBadgePillV2({
                themeMode: this.themeMode,
                text: SettingsStrings.tr('ai_cap_reasoning_no', this.appLangCode),
                tone: StatusBadgeTone.NEUTRAL
              })
            }
            if ((this.item.subtitle ?? '').length > 0) {
              Text(this.item.subtitle ?? '')
                .fontSize(10.5)
                .fontColor(this.palette().textMuted)
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })
                .layoutWeight(1)
            }
          }
          .width('100%')
          .alignItems(VerticalAlign.Center)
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
    .width('100%')
    .padding({ left: 12, right: 12, top: 10, bottom: 10 })
    .borderRadius(12)
    .backgroundColor(this.item.selected ? this.palette().accentSoft : this.palette().surfaceAlt)
    .border({
      width: 1,
      color: this.item.selected ? this.palette().accent : this.palette().border
    })
    .alignItems(VerticalAlign.Center)
    .onClick(() => {
      this.onChoose(this.item.modelId);
    })
  }
}

@ReusableV2
@ComponentV2
export struct AiProviderPresetItemDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param item: AiProviderPresetOptionItem = createPlaceholderPresetOption();
  @Event onChoose: (presetId: string) => void = (_id: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 10 }) {
      Column({ space: 4 }) {
        Row({ space: 6 }) {
          Text(this.item.title)
            .fontSize(14)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.item.selected ? this.palette().accent : this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)
          if (this.item.badgeText.length > 0) {
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: this.item.badgeText,
              tone: this.item.badgeTone
            })
          }
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        Text(this.item.subtitle)
          .fontSize(11.5)
          .fontColor(this.palette().textSub)
          .maxLines(2)
          .textOverflow({ overflow: TextOverflow.Ellipsis })

        if (this.item.endpointPreview.length > 0) {
          Text(
            this.item.defaultModel.length > 0
              ? `${this.item.endpointPreview}  ·  ${this.item.defaultModel}`
              : this.item.endpointPreview
          )
            .fontSize(10.5)
            .fontColor(this.palette().textMuted)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        }
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)

      if (this.item.selected) {
        Text('✓')
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().accent)
      }
    }
    .width('100%')
    .padding(12)
    .borderRadius(14)
    .backgroundColor(this.item.selected ? this.palette().accentSoft : this.palette().surfaceAlt)
    .border({
      width: 1,
      color: this.item.selected ? this.palette().accent : this.palette().border
    })
    .alignItems(VerticalAlign.Center)
    .onClick(() => {
      this.onChoose(this.item.id);
    })
  }
}

@ReusableV2
@ComponentV2
export struct AiProfileItemDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param appLangCode: string = AppStrings.currentLanguageCode();
  @Param item: AiProfileOptionItem = createPlaceholderProfileOption();
  @Event onSelectProfile: (profileId: string) => void = (_id: string) => {};
  @Event onDeleteProfile: (profileId: string) => void = (_id: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 8 }) {
      Column({ space: 4 }) {
        Row({ space: 6 }) {
          Text(this.item.title)
            .fontSize(14)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.item.selected ? this.palette().accent : this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)
          if (this.item.secretBadgeText.length > 0) {
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: this.item.secretBadgeText,
              tone: this.item.secretBadgeTone
            })
          }
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        if (this.item.subtitle.length > 0) {
          Text(this.item.subtitle)
            .fontSize(11.5)
            .fontColor(this.palette().textSub)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        }
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)

      if (this.item.selected) {
        Text('✓')
          .fontSize(15)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().accent)
      }

      if (this.item.canDelete) {
        Text(SettingsStrings.tr('ai_profile_del_btn', this.appLangCode))
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().danger)
          .padding({ left: 8, right: 8, top: 4, bottom: 4 })
          .borderRadius(999)
          .backgroundColor(this.palette().dangerSoft)
          .onClick(() => {
            this.onDeleteProfile(this.item.id);
          })
      }
    }
    .width('100%')
    .padding(12)
    .borderRadius(14)
    .backgroundColor(this.item.selected ? this.palette().accentSoft : this.palette().surfaceAlt)
    .border({
      width: 1,
      color: this.item.selected ? this.palette().accent : this.palette().border
    })
    .alignItems(VerticalAlign.Center)
    .onClick(() => {
      this.onSelectProfile(this.item.id);
    })
  }
}

@ReusableV2
@ComponentV2
export struct SettingsChoiceItemDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param item: SettingsChoiceOptionItem = createPlaceholderChoiceOption();
  @Event onChoose: (id: string) => void = (_id: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 8 }) {
      Column({ space: 3 }) {
        Row({ space: 6 }) {
          Text(this.item.title)
            .fontSize(13.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.item.selected ? this.palette().accent : this.palette().text)
            .layoutWeight(1)
          if (this.item.badgeText.length > 0) {
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: this.item.badgeText,
              tone: this.item.badgeTone
            })
          }
        }
        .width('100%')
        if (this.item.subtitle.length > 0) {
          Text(this.item.subtitle)
            .fontSize(11)
            .fontColor(this.palette().textSub)
            .maxLines(2)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        }
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)

      if (this.item.selected) {
        Text('✓')
          .fontSize(15)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().accent)
      }
    }
    .width('100%')
    .padding(12)
    .borderRadius(14)
    .backgroundColor(this.item.selected ? this.palette().accentSoft : this.palette().surfaceAlt)
    .border({
      width: 1,
      color: this.item.selected ? this.palette().accent : this.palette().border
    })
    .alignItems(VerticalAlign.Center)
    .onClick(() => {
      this.onChoose(this.item.id);
    })
  }
}

@ReusableV2
@ComponentV2
export struct AudioRouteItemDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param route: AudioRouteEndpoint = createPlaceholderAudioRouteEndpoint();
  @Event onSelectRoute: (route: AudioRouteEndpoint) => void = (_route: AudioRouteEndpoint) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 8 }) {
      Text(this.route.label)
        .fontSize(13.5)
        .fontWeight(FontWeight.Medium)
        .fontColor(this.route.selected ? this.palette().accent : this.palette().text)
        .layoutWeight(1)
      if (this.route.selected) {
        StatusBadgePillV2({ themeMode: this.themeMode, text: 'ACTIVE', tone: StatusBadgeTone.SUCCESS })
      }
    }
    .width('100%')
    .padding({ left: 12, right: 12, top: 10, bottom: 10 })
    .borderRadius(12)
    .backgroundColor(this.route.selected ? this.palette().accentSoft : this.palette().surfaceAlt)
    .border({
      width: 1,
      color: this.route.selected ? this.palette().accent : this.palette().border
    })
    .onClick(() => {
      this.onSelectRoute(this.route);
    })
  }
}

@ReusableV2
@ComponentV2
export struct DiagEventItemDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param appLangCode: string = AppStrings.currentLanguageCode();
  @Param record: CrashEvidenceRecord = createPlaceholderCrashEvidence();

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Column({ space: 4 }) {
      Row({ space: 6 }) {
        StatusBadgePillV2({ themeMode: this.themeMode, text: this.record.category, tone: StatusBadgeTone.WARNING })
        Text(AppLocale.formatMonthDayTime(this.record.recordedAtMs))
          .fontSize(11)
          .fontColor(this.palette().textMuted)
      }
      .width('100%')
      Text(this.record.summary)
        .fontSize(12.5)
        .fontWeight(FontWeight.Medium)
        .fontColor(this.palette().text)
      if (this.record.details.length > 0) {
        Text(this.record.details)
          .fontSize(11)
          .fontColor(this.palette().textSub)
          .maxLines(2)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
      }
    }
    .width('100%')
    .padding(10)
    .borderRadius(12)
    .backgroundColor(this.palette().surfaceAlt)
    .alignItems(HorizontalAlign.Start)
  }
}

@ReusableV2
@ComponentV2
export struct SettingsComboOptionDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param item: SettingsChoiceOptionItem = createPlaceholderChoiceOption();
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
export struct SettingsComboBox {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param selectedTitle: string = '';
  @Param selectedSubtitle: string = '';
  @Param items: Array<SettingsChoiceOptionItem> = [];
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
        Repeat<SettingsChoiceOptionItem>(this.items)
          .each((ri: RepeatItem<SettingsChoiceOptionItem>) => {
            ListItem() {
              SettingsComboOptionDelegate({
                themeMode: this.themeMode,
                item: ri.item,
                onChoose: (id: string) => {
                  this.menuOpen = false;
                  this.onChoose(id);
                }
              })
            }
          })
          .key((item: SettingsChoiceOptionItem) =>
            `${settingsChoiceOptionKey(item)}_${item.selected}_${item.title}_${item.subtitle}`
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
