// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { APP_LANGUAGE_STORAGE_KEY, AppStrings, AppearanceMode } from 'core_model';
import { COHAVORA_THEME_MODE_KEY, CohavoraPalette, paletteForMode } from 'core_designsystem';
import { ChannelDndBellGlyph } from '../ChannelGlyphs';
import {
  GuildRailItem,
  GuildRailItemKind,
  OOPZ_FLUORESCENT_GREEN,
  OOPZ_FLUORESCENT_GREEN_SOFT,
  OOPZ_LIVE_RED,
  createPlaceholderGuildRailItem
} from '../ChannelTypes';

@Reusable
@Component
export struct GuildRailItemDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop item: GuildRailItem = createPlaceholderGuildRailItem();
  onSelectFriendsDm: () => void = () => {};
  onSelectGuild: (guildId: string) => void = (_guildId: string) => {};
  onLongPressGuild: (guildId: string) => void = (_guildId: string) => {};
  onAddOrJoinGuild: () => void = () => {};

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextItem: Object | undefined | null = params['item'];
    this.item = nextItem !== undefined && nextItem !== null
      ? (nextItem as GuildRailItem)
      : createPlaceholderGuildRailItem();
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    if (this.item.kind === GuildRailItemKind.DIVIDER) {
      Column() {
        Column()
          .width(30)
          .height(1.5)
          .borderRadius(1)
          .backgroundColor(this.palette().border)
      }
      .width(60)
      .height(14)
      .justifyContent(FlexAlign.Center)
      .alignItems(HorizontalAlign.Center)
    } else if (this.item.kind === GuildRailItemKind.FRIENDS_DM) {
      Stack({ alignContent: Alignment.Start }) {
        if (this.item.active) {
          Column()
            .width(4)
            .height(26)
            .borderRadius({ topRight: 4, bottomRight: 4 })
            .backgroundColor(OOPZ_FLUORESCENT_GREEN)
        }

        Stack({ alignContent: Alignment.TopEnd }) {
          Stack({ alignContent: Alignment.Center }) {
            SymbolGlyph($r('sys.symbol.person_2_fill'))
              .fontSize(20)
              .fontColor([this.item.active ? OOPZ_FLUORESCENT_GREEN : this.palette().text])
              .accessibilityLevel('no')
          }
          .width(42)
          .height(42)
          .borderRadius(this.item.active ? 13 : 16)
          .backgroundColor(this.item.active ? OOPZ_FLUORESCENT_GREEN_SOFT : this.palette().surfaceAlt)
          .border({
            width: this.item.active ? 1.5 : 1,
            color: this.item.active ? OOPZ_FLUORESCENT_GREEN : this.palette().border
          })

          if (this.item.unreadCount > 0) {
            Text(this.item.unreadCount > 99 ? '99+' : `${this.item.unreadCount}`)
              .fontSize(9.5)
              .fontWeight(FontWeight.Bold)
              .fontColor('#FFFFFFFF')
              .padding({ left: 4.5, right: 4.5, top: 1, bottom: 1 })
              .borderRadius(999)
              .backgroundColor(OOPZ_LIVE_RED)
              .offset({ x: 3, y: -3 })
          }
        }
        .width(60)
        .align(Alignment.Center)
        .padding({ left: 9, right: 9 })
      }
      .width(60)
      .height(50)
      .accessibilityText(this.item.name)
      .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.95 })
      .onClick(() => {
        this.onSelectFriendsDm();
      })
    } else if (this.item.kind === GuildRailItemKind.ADD_GUILD) {
      Column() {
        Stack({ alignContent: Alignment.Center }) {
          SymbolGlyph($r('sys.symbol.plus'))
            .fontSize(20)
            .fontColor([OOPZ_FLUORESCENT_GREEN])
            .accessibilityLevel('no')
        }
        .width(42)
        .height(42)
        .borderRadius(16)
        .backgroundColor(this.palette().surfaceAlt)
        .border({
          width: 1,
          color: this.palette().border
        })
      }
      .width(60)
      .height(50)
      .justifyContent(FlexAlign.Center)
      .alignItems(HorizontalAlign.Center)
      .accessibilityText(this.item.name)
      .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.95 })
      .onClick(() => {
        this.onAddOrJoinGuild();
      })
    } else {
      Stack({ alignContent: Alignment.Start }) {
        if (this.item.active) {
          Column()
            .width(4)
            .height(28)
            .borderRadius({ topRight: 4, bottomRight: 4 })
            .backgroundColor(OOPZ_FLUORESCENT_GREEN)
        }

        Column() {
          Stack({ alignContent: Alignment.Center }) {
            Stack({ alignContent: Alignment.Center }) {
              Text(this.item.iconText)
                .fontSize(14)
                .fontWeight(FontWeight.Bold)
                .fontColor('#FFFFFFFF')
                .maxLines(1)
            }
            .width(42)
            .height(42)
            .borderRadius(this.item.active ? 13 : 16)
            .backgroundColor(this.item.iconColor)
            .border({
              width: this.item.active ? 2 : 0,
              color: OOPZ_FLUORESCENT_GREEN
            })

            if (this.item.unreadCount > 0) {
              Text(this.item.unreadCount > 99 ? '99+' : `${this.item.unreadCount}`)
                .fontSize(9)
                .fontWeight(FontWeight.Bold)
                .fontColor('#FFFFFFFF')
                .padding({ left: 4, right: 4, top: 1, bottom: 1 })
                .borderRadius(999)
                .backgroundColor(OOPZ_LIVE_RED)
                .position({ x: 24, y: -3 })
            }

            if (this.item.dndMuted) {
              Stack({ alignContent: Alignment.Center }) {
                ChannelDndBellGlyph({ colorHex: '#FFF59E0B', sizeVp: 10 })
              }
              .width(15)
              .height(15)
              .borderRadius(999)
              .backgroundColor('#E60F172A')
              .position({ x: -2, y: -2 })
            }

            if (this.item.connectedVoice) {
              Stack({ alignContent: Alignment.Center }) {
                SymbolGlyph($r('sys.symbol.speaker_wave_2_fill'))
                  .fontSize(10)
                  .fontColor(['#FF052E16'])
                  .accessibilityLevel('no')
              }
              .width(17)
              .height(17)
              .borderRadius(999)
              .backgroundColor(OOPZ_FLUORESCENT_GREEN)
              .border({ width: 1.5, color: this.palette().bg })
              .position({ x: 27, y: 27 })
            }
          }
          .width(44)
          .height(44)
        }
        .width(60)
        .alignItems(HorizontalAlign.Center)
      }
      .width(60)
      .height(50)
      .accessibilityText(this.item.name)
      .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.95 })
      .onClick(() => {
        this.onSelectGuild(this.item.guildId);
      })
      .gesture(
        LongPressGesture({ repeat: false })
          .onAction(() => {
            this.onLongPressGuild(this.item.guildId);
          })
      )
    }
  }
}
