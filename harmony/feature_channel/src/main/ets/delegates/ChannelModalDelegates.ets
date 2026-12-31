// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { APP_LANGUAGE_STORAGE_KEY, AppStrings, AppearanceMode } from 'core_model';
import { AvatarCircle, COHAVORA_THEME_MODE_KEY, CohavoraPalette, paletteForMode } from 'core_designsystem';
import { ChannelDualMuteBadges } from '../ChannelGlyphs';
import { ChannelStrings } from '../ChannelStrings';
import {
  OOPZ_FLUORESCENT_GREEN,
  OOPZ_FLUORESCENT_GREEN_SOFT,
  OOPZ_LIVE_RED,
  QuickSwitcherRowItem,
  RoleOptionRowItem,
  TemplateCardRowItem,
  TemplatePreviewRowItem,
  TemplatePreviewRowKind,
  VoiceStageMemberCardItem,
  createPlaceholderQuickSwitcherRow,
  createPlaceholderRoleOptionRow,
  createPlaceholderStageMemberCard,
  createPlaceholderTemplateCard,
  createPlaceholderTemplatePreviewRow
} from '../ChannelTypes';

@Reusable
@Component
export struct VoiceStageMemberCardDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop item: VoiceStageMemberCardItem = createPlaceholderStageMemberCard();
  onSelectFocusMember: (userId: string) => void = (_u: string) => {};
  onOpenMemberMenu: (userId: string) => void = (_u: string) => {};

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextItem: Object | undefined | null = params['item'];
    this.item = nextItem !== undefined && nextItem !== null
      ? (nextItem as VoiceStageMemberCardItem)
      : createPlaceholderStageMemberCard();
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 8 }) {
      Stack({ alignContent: Alignment.Center }) {
        AvatarCircle({
          displayName: this.item.nickname,
          sizeVp: 32,
          highlighted: this.item.speaking
        })
      }
      .width(36)
      .height(36)
      .borderRadius(999)
      .border({
        width: this.item.speaking ? 2 : 0,
        color: this.item.speaking ? OOPZ_FLUORESCENT_GREEN : 'transparent'
      })

      Column({ space: 2 }) {
        Row({ space: 4 }) {
          Text(this.item.nickname)
            .fontSize(12.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.item.speaking ? OOPZ_FLUORESCENT_GREEN : this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })

          if (this.item.screenSharing || this.item.cameraOn) {
            Text(
              ChannelStrings.tr(
                this.item.selectedForStage ? 'ch_stage_stop_watching_btn' : 'ch_stage_watch_stream_btn',
                this.appLangCode
              )
            )
              .fontSize(9)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.item.selectedForStage ? '#FFFFFFFF' : '#FF052E16')
              .padding({ left: 6, right: 6, top: 1.5, bottom: 1.5 })
              .borderRadius(999)
              .backgroundColor(this.item.selectedForStage ? OOPZ_LIVE_RED : OOPZ_FLUORESCENT_GREEN)
          }
        }
        .alignItems(VerticalAlign.Center)

        if (!this.item.isLocal && (this.item.locallyMuted || this.item.localVolumePct !== 100)) {
          Text(this.item.locallyMuted ? '0%' : `${this.item.localVolumePct}%`)
            .fontSize(10)
            .fontColor(this.item.locallyMuted ? OOPZ_LIVE_RED : OOPZ_FLUORESCENT_GREEN)
        } else if (this.item.roleBadge.trim().length > 0) {
          Text(this.item.roleBadge)
            .fontSize(10)
            .fontColor(this.palette().textMuted)
            .maxLines(1)
        }
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)

      ChannelDualMuteBadges({
        micMuted: this.item.selfMuted || this.item.serverMuted,
        deafened: this.item.selfDeafened,
        iconSizeVp: 12,
        langCode: this.appLangCode
      })

      if (!this.item.isLocal) {
        Button() {
          Text('⋯')
            .fontSize(13)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().textSub)
        }
        .width(24)
        .height(24)
        .borderRadius(6)
        .backgroundColor('transparent')
        .accessibilityText(ChannelStrings.tr('ch_member_menu_title', this.appLangCode))
        .onClick(() => {
          this.onOpenMemberMenu(this.item.userId);
        })
      }
    }
    .padding({ left: 10, right: 8, top: 7, bottom: 7 })
    .borderRadius(12)
    .backgroundColor(this.item.selectedForStage ? OOPZ_FLUORESCENT_GREEN_SOFT : this.palette().surfaceAlt)
    .border({
      width: 1,
      color: this.item.selectedForStage || this.item.speaking ? OOPZ_FLUORESCENT_GREEN : this.palette().border
    })
    .alignItems(VerticalAlign.Center)
    .accessibilityText(this.item.nickname)
    .onClick(() => {
      if (this.item.screenSharing || this.item.cameraOn) {
        this.onSelectFocusMember(this.item.userId);
      } else if (!this.item.isLocal) {
        this.onOpenMemberMenu(this.item.userId);
      }
    })
  }
}

@Reusable
@Component
export struct TemplateCardDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;

  @Prop item: TemplateCardRowItem = createPlaceholderTemplateCard();
  onSelectTemplate: (key: string) => void = (_k: string) => {};

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextItem: Object | undefined | null = params['item'];
    this.item = nextItem !== undefined && nextItem !== null
      ? (nextItem as TemplateCardRowItem)
      : createPlaceholderTemplateCard();
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 10 }) {
      Stack({ alignContent: Alignment.Center }) {
        Text(this.item.iconText)
          .fontSize(13.5)
          .fontWeight(FontWeight.Bold)
          .fontColor('#FFFFFFFF')
      }
      .width(38)
      .height(38)
      .borderRadius(12)
      .backgroundColor(this.item.iconColor)

      Column({ space: 2 }) {
        Text(this.item.name)
          .fontSize(13.5)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.item.selected ? OOPZ_FLUORESCENT_GREEN : this.palette().text)
          .maxLines(1)
        Text(this.item.description)
          .fontSize(11)
          .lineHeight(15)
          .fontColor(this.palette().textSub)
          .maxLines(2)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)
    }
    .width('100%')
    .padding(10)
    .borderRadius(12)
    .backgroundColor(this.item.selected ? OOPZ_FLUORESCENT_GREEN_SOFT : this.palette().surfaceAlt)
    .border({
      width: 1.5,
      color: this.item.selected ? OOPZ_FLUORESCENT_GREEN : this.palette().border
    })
    .alignItems(VerticalAlign.Center)
    .accessibilityText(this.item.name)
    .onClick(() => {
      this.onSelectTemplate(this.item.key);
    })
  }
}

@Reusable
@Component
export struct TemplatePreviewRowDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;

  @Prop item: TemplatePreviewRowItem = createPlaceholderTemplatePreviewRow();

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextItem: Object | undefined | null = params['item'];
    this.item = nextItem !== undefined && nextItem !== null
      ? (nextItem as TemplatePreviewRowItem)
      : createPlaceholderTemplatePreviewRow();
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    if (this.item.kind === TemplatePreviewRowKind.SECTION_HEADER) {
      Row({ space: 6 }) {
        Text(this.item.title)
          .fontSize(11.5)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().textMuted)
          .layoutWeight(1)
        if (this.item.badgeText.length > 0) {
          Text(this.item.badgeText)
            .fontSize(10)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().accent)
        }
      }
      .width('100%')
      .padding({ top: 8, bottom: 2 })
    } else if (this.item.kind === TemplatePreviewRowKind.CHANNEL_ITEM) {
      Row({ space: 8 }) {
        if (this.item.isVoice) {
          SymbolGlyph($r('sys.symbol.speaker_wave_2_fill'))
            .fontSize(13)
            .fontColor([OOPZ_FLUORESCENT_GREEN])
            .accessibilityLevel('no')
        }
        Column({ space: 2 }) {
          Row({ space: 6 }) {
            Text(this.item.title)
              .fontSize(12.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .layoutWeight(1)
            if (this.item.badgeText.length > 0) {
              Text(this.item.badgeText)
                .fontSize(10)
                .fontColor(this.palette().textMuted)
                .padding({ left: 6, right: 6, top: 1, bottom: 1 })
                .borderRadius(6)
                .backgroundColor(this.palette().surface)
            }
          }
          .width('100%')

          if (this.item.subtitle.length > 0) {
            Text(this.item.subtitle)
              .fontSize(11)
              .fontColor(this.palette().textSub)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
          }
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)
      }
      .width('100%')
      .padding({ left: 10, right: 10, top: 7, bottom: 7 })
      .borderRadius(10)
      .backgroundColor(this.palette().surfaceAlt)
      .alignItems(VerticalAlign.Center)
    } else {
      Row({ space: 8 }) {
        Circle({ width: 10, height: 10 })
          .fill(this.item.accentColorHex.length > 0 ? this.item.accentColorHex : OOPZ_FLUORESCENT_GREEN)
          .accessibilityLevel('no')

        Column({ space: 2 }) {
          Text(this.item.title)
            .fontSize(12.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
          Text(this.item.subtitle)
            .fontSize(11)
            .lineHeight(15)
            .fontColor(this.palette().textSub)
            .maxLines(2)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)
      }
      .width('100%')
      .padding({ left: 10, right: 10, top: 7, bottom: 7 })
      .borderRadius(10)
      .backgroundColor(this.palette().surfaceAlt)
      .alignItems(VerticalAlign.Center)
    }
  }
}

@Reusable
@Component
export struct RoleOptionRowDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;

  @Prop item: RoleOptionRowItem = createPlaceholderRoleOptionRow();
  onToggleRole: (roleId: string, nextChecked: boolean) => void = (_id: string, _c: boolean) => {};

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextItem: Object | undefined | null = params['item'];
    this.item = nextItem !== undefined && nextItem !== null
      ? (nextItem as RoleOptionRowItem)
      : createPlaceholderRoleOptionRow();
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 10 }) {
      Circle({ width: 10, height: 10 })
        .fill(this.item.colorHex)
        .accessibilityLevel('no')

      Text(this.item.name)
        .fontSize(13)
        .fontWeight(FontWeight.Medium)
        .fontColor(this.palette().text)
        .layoutWeight(1)

      Text(this.item.checked ? '✓' : '')
        .fontSize(13)
        .fontWeight(FontWeight.Bold)
        .fontColor(OOPZ_FLUORESCENT_GREEN)
        .width(22)
        .textAlign(TextAlign.Center)
    }
    .width('100%')
    .padding({ left: 12, right: 12, top: 9, bottom: 9 })
    .borderRadius(10)
    .backgroundColor(this.item.checked ? OOPZ_FLUORESCENT_GREEN_SOFT : this.palette().surfaceAlt)
    .border({
      width: 1,
      color: this.item.checked ? OOPZ_FLUORESCENT_GREEN : this.palette().border
    })
    .opacity(this.item.editable ? 1.0 : 0.6)
    .accessibilityText(this.item.name)
    .onClick(() => {
      if (this.item.editable) {
        this.onToggleRole(this.item.roleId, !this.item.checked);
      }
    })
  }
}

@Reusable
@Component
export struct QuickSwitcherRowDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;

  @Prop item: QuickSwitcherRowItem = createPlaceholderQuickSwitcherRow();
  onChooseTarget: (item: QuickSwitcherRowItem) => void = (_i: QuickSwitcherRowItem) => {};

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextItem: Object | undefined | null = params['item'];
    this.item = nextItem !== undefined && nextItem !== null
      ? (nextItem as QuickSwitcherRowItem)
      : createPlaceholderQuickSwitcherRow();
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 10 }) {
      Column({ space: 2 }) {
        Text(this.item.title)
          .fontSize(13.5)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .maxLines(1)
        if (this.item.subtitle.length > 0) {
          Text(this.item.subtitle)
            .fontSize(11)
            .fontColor(this.palette().textSub)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        }
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)

      Text(this.item.badgeText)
        .fontSize(10)
        .fontWeight(FontWeight.Bold)
        .fontColor(OOPZ_FLUORESCENT_GREEN)
        .padding({ left: 7, right: 7, top: 2, bottom: 2 })
        .borderRadius(999)
        .backgroundColor(OOPZ_FLUORESCENT_GREEN_SOFT)
    }
    .width('100%')
    .padding({ left: 12, right: 12, top: 9, bottom: 9 })
    .borderRadius(10)
    .backgroundColor(this.palette().surfaceAlt)
    .alignItems(VerticalAlign.Center)
    .accessibilityText(this.item.title)
    .onClick(() => {
      this.onChooseTarget(this.item);
    })
  }
}
