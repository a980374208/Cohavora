// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { APP_LANGUAGE_STORAGE_KEY, AppStrings, AppearanceMode, resolveChannelMediaUrl } from 'core_model';
import { AvatarCircle, COHAVORA_THEME_MODE_KEY, CohavoraPalette, paletteForMode } from 'core_designsystem';
import { ChannelDualMuteBadges } from '../ChannelGlyphs';
import { ChannelStrings } from '../ChannelStrings';
import {
  GuildMemberRosterRowItem,
  GuildRosterRowKind,
  OOPZ_FLUORESCENT_GREEN,
  OOPZ_LIVE_RED,
  createPlaceholderRosterRow
} from '../ChannelTypes';

@Reusable
@Component
export struct GuildMemberRowDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop item: GuildMemberRosterRowItem = createPlaceholderRosterRow();
  onOpenMemberMenu: (userId: string, activeChannelId: string) => void = (_u: string, _c: string) => {};

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextItem: Object | undefined | null = params['item'];
    this.item = nextItem !== undefined && nextItem !== null
      ? (nextItem as GuildMemberRosterRowItem)
      : createPlaceholderRosterRow();
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    if (this.item.kind === GuildRosterRowKind.GROUP_HEADER) {
      Text(this.item.groupTitle)
        .fontSize(11)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.palette().textMuted)
        .width('100%')
        .padding({ left: 10, right: 10, top: 10, bottom: 4 })
    } else {
      Row({ space: 8 }) {
        AvatarCircle({
          displayName: this.item.nickname,
          imageUrl: resolveChannelMediaUrl(this.item.avatarUrl),
          sizeVp: 32,
          highlighted: this.item.online,
          presenceStatus: this.item.online ? this.item.presenceStatus : ''
        })

        Column({ space: 2 }) {
          Row({ space: 5 }) {
            Text(this.item.nickname)
              .fontSize(13)
              .fontWeight(FontWeight.Medium)
              .fontColor(
                this.item.online
                  ? (this.item.roleColor.trim().length > 0 ? this.item.roleColor : this.palette().text)
                  : this.palette().textMuted
              )
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
              .constraintSize({ maxWidth: 120 })

            if (this.item.isOwner) {
              Text(`👑 ${ChannelStrings.tr('ch_roster_owner_badge', this.appLangCode)}`)
                .fontSize(9)
                .fontWeight(FontWeight.Bold)
                .fontColor('#FFF59E0B')
                .padding({ left: 4, right: 4, top: 1, bottom: 1 })
                .borderRadius(4)
                .backgroundColor('#26F59E0B')
            } else if (this.item.roleBadge.trim().length > 0) {
              Text(this.item.roleBadge)
                .fontSize(9)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.item.online ? this.palette().accent : this.palette().textMuted)
                .padding({ left: 4, right: 4, top: 1, bottom: 1 })
                .borderRadius(4)
                .backgroundColor(this.item.online ? this.palette().accentSoft : this.palette().surfaceAlt)
            }
          }
          .alignItems(VerticalAlign.Center)

          if (this.item.activeChannelName.trim().length > 0) {
            Row({ space: 4 }) {
              Text(ChannelStrings.fmt('ch_roster_in_voice_fmt', this.appLangCode, this.item.activeChannelName))
                .fontSize(10.5)
                .fontColor(this.item.online ? OOPZ_FLUORESCENT_GREEN : this.palette().textMuted)
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })
              if (this.item.screenSharing) {
                Text(ChannelStrings.tr('ch_tree_streaming_badge', this.appLangCode))
                  .fontSize(8.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor('#FFFFFFFF')
                  .padding({ left: 4, right: 4, top: 0.5, bottom: 0.5 })
                  .borderRadius(3)
                  .backgroundColor(OOPZ_LIVE_RED)
              }
            }
          } else if (this.item.signature.trim().length > 0) {
            Text(this.item.signature)
              .fontSize(10.5)
              .fontColor(this.palette().textMuted)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
          }
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)

        if (this.item.locallyMuted || this.item.localVolumePct !== 100) {
          Text(this.item.locallyMuted ? '0%' : `${this.item.localVolumePct}%`)
            .fontSize(9.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.item.locallyMuted ? OOPZ_LIVE_RED : OOPZ_FLUORESCENT_GREEN)
        }

        if (this.item.activeChannelId.length > 0) {
          ChannelDualMuteBadges({
            micMuted: this.item.selfMuted,
            deafened: this.item.selfDeafened,
            iconSizeVp: 11,
            langCode: this.appLangCode
          })
        }
      }
      .width('100%')
      .padding({ left: 10, right: 10, top: 6, bottom: 6 })
      .borderRadius(10)
      .opacity(this.item.online ? 1.0 : 0.45)
      .alignItems(VerticalAlign.Center)
      .accessibilityText(this.item.nickname)
      .onClick(() => {
        this.onOpenMemberMenu(this.item.userId, this.item.activeChannelId);
      })
    }
  }
}
