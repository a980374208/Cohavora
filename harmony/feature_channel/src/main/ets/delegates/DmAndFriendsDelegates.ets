// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  APP_LANGUAGE_STORAGE_KEY,
  AppStrings,
  AppearanceMode,
  CallType,
  UserPresenceStatus,
  resolveChannelMediaUrl
} from 'core_model';
import {
  AvatarCircle,
  COHAVORA_EFFECT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  CohavoraPalette,
  StatusBadgePill,
  StatusBadgeTone,
  cardGlass,
  effectiveGlassBorder,
  paletteForMode
} from 'core_designsystem';
import { ChannelStrings } from '../ChannelStrings';
import {
  ChannelFriendRowItem,
  ChannelFriendRowKind,
  DmThreadRowItem,
  OOPZ_FLUORESCENT_GREEN,
  OOPZ_FLUORESCENT_GREEN_SOFT,
  OOPZ_LIVE_RED,
  createPlaceholderDmThreadRow,
  createPlaceholderFriendRow,
  formatClockHhMm
} from '../ChannelTypes';

@Reusable
@Component
export struct DmThreadRowDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop item: DmThreadRowItem = createPlaceholderDmThreadRow();
  onSelectThread: (threadId: string, peerUserId: string) => void = (_t: string, _p: string) => {};

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextItem: Object | undefined | null = params['item'];
    this.item = nextItem !== undefined && nextItem !== null
      ? (nextItem as DmThreadRowItem)
      : createPlaceholderDmThreadRow();
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 10 }) {
      AvatarCircle({
        displayName: this.item.peerNickname,
        sizeVp: 36,
        highlighted: this.item.online,
        presenceStatus: this.item.online ? UserPresenceStatus.ONLINE : UserPresenceStatus.OFFLINE
      })

      Column({ space: 3 }) {
        Row({ space: 5 }) {
          Text(this.item.peerNickname)
            .fontSize(13.5)
            .fontWeight(this.item.selected || this.item.unreadCount > 0 ? FontWeight.Bold : FontWeight.Medium)
            .fontColor(this.item.selected ? OOPZ_FLUORESCENT_GREEN : this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)

          if (this.item.isSystem) {
            Text(
              this.item.systemBadge.trim().length > 0
                ? this.item.systemBadge
                : ChannelStrings.tr('ch_dm_system_badge', this.appLangCode)
            )
              .fontSize(9)
              .fontWeight(FontWeight.Bold)
              .fontColor('#FF052E16')
              .padding({ left: 4, right: 4, top: 1, bottom: 1 })
              .borderRadius(4)
              .backgroundColor(OOPZ_FLUORESCENT_GREEN)
          }

          if (this.item.lastMsgAtMs > 0) {
            Text(formatClockHhMm(this.item.lastMsgAtMs))
              .fontSize(10)
              .fontColor(this.palette().textMuted)
          }
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        Row({ space: 6 }) {
          Text(this.item.lastPreview.trim().length > 0 ? this.item.lastPreview : this.item.peerSignature)
            .fontSize(11.5)
            .fontColor(this.palette().textSub)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)

          if (this.item.unreadCount > 0) {
            Text(this.item.unreadCount > 99 ? '99+' : `${this.item.unreadCount}`)
              .fontSize(9.5)
              .fontWeight(FontWeight.Bold)
              .fontColor('#FFFFFFFF')
              .padding({ left: 5, right: 5, top: 1, bottom: 1 })
              .borderRadius(999)
              .backgroundColor(OOPZ_LIVE_RED)
          }
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)
    }
    .width('100%')
    .padding({ left: 10, right: 10, top: 8, bottom: 8 })
    .borderRadius(10)
    .backgroundColor(this.item.selected ? OOPZ_FLUORESCENT_GREEN_SOFT : 'transparent')
    .border({
      width: this.item.selected ? 1 : 0,
      color: this.item.selected ? OOPZ_FLUORESCENT_GREEN : 'transparent'
    })
    .alignItems(VerticalAlign.Center)
    .accessibilityText(this.item.peerNickname)
    .onClick(() => {
      this.onSelectThread(this.item.threadId, this.item.peerUserId);
    })
  }
}

@Reusable
@Component
export struct ChannelFriendRowDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'nebula';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop item: ChannelFriendRowItem = createPlaceholderFriendRow();
  onOpenDmWithFriend: (userId: string, displayName: string) => void = (_u: string, _n: string) => {};
  onPullFriendToVoice: (userId: string, displayName: string) => void = (_u: string, _n: string) => {};
  onStartDirectCall: (userId: string, displayName: string, callType: CallType) => void =
    (_u: string, _n: string, _t: CallType) => {};
  onToggleIntimate: (userId: string, nextIntimate: boolean) => void = (_u: string, _i: boolean) => {};
  onToggleBlocked: (userId: string, nextBlocked: boolean) => void = (_u: string, _b: boolean) => {};
  onRespondRequest: (requestId: string, accept: boolean) => void = (_r: string, _a: boolean) => {};

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextItem: Object | undefined | null = params['item'];
    this.item = nextItem !== undefined && nextItem !== null
      ? (nextItem as ChannelFriendRowItem)
      : createPlaceholderFriendRow();
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    if (this.item.kind === ChannelFriendRowKind.REQUEST) {
      Row({ space: 10 }) {
        AvatarCircle({
          displayName: this.item.displayName,
          imageUrl: resolveChannelMediaUrl(this.item.faceUrl),
          sizeVp: 40
        })

        Column({ space: 3 }) {
          Text(this.item.displayName)
            .fontSize(14)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .maxLines(1)
          Text(this.item.requestGreeting.trim().length > 0 ? this.item.requestGreeting : this.item.userId)
            .fontSize(11.5)
            .fontColor(this.palette().textSub)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)

        Row({ space: 6 }) {
          Button(ChannelStrings.tr('ch_req_reject', this.appLangCode))
            .height(30)
            .fontSize(11.5)
            .fontColor(this.palette().textSub)
            .backgroundColor(this.palette().surfaceAlt)
            .borderRadius(999)
            .padding({ left: 10, right: 10 })
            .onClick(() => {
              this.onRespondRequest(this.item.requestId, false);
            })

          Button(ChannelStrings.tr('ch_req_accept', this.appLangCode))
            .height(30)
            .fontSize(11.5)
            .fontWeight(FontWeight.Bold)
            .fontColor('#FF052E16')
            .backgroundColor(OOPZ_FLUORESCENT_GREEN)
            .borderRadius(999)
            .padding({ left: 12, right: 12 })
            .onClick(() => {
              this.onRespondRequest(this.item.requestId, true);
            })
        }
      }
      .width('100%')
      .padding(12)
      .borderRadius(14)
      .backgroundColor(cardGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
      .border({ width: 1, color: effectiveGlassBorder(this.palette(), this.effectMode) })
      .alignItems(VerticalAlign.Center)
    } else {
      Column({ space: 8 }) {
        Row({ space: 10 }) {
          AvatarCircle({
            displayName: this.item.displayName,
            imageUrl: resolveChannelMediaUrl(this.item.faceUrl),
            sizeVp: 40,
            highlighted:
              this.item.presenceStatus === UserPresenceStatus.ONLINE ||
              this.item.presenceStatus === UserPresenceStatus.IN_MEETING,
            presenceStatus: this.item.presenceStatus
          })

          Column({ space: 3 }) {
            Row({ space: 6 }) {
              Text(this.item.displayName)
                .fontSize(14)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })

              if (this.item.isIntimate) {
                StatusBadgePill({
                  text: ChannelStrings.tr('ch_friend_badge_intimate', this.appLangCode),
                  tone: StatusBadgeTone.WARNING
                })
              }
              if (this.item.isBlocked) {
                StatusBadgePill({
                  text: ChannelStrings.tr('ch_friend_badge_blocked', this.appLangCode),
                  tone: StatusBadgeTone.DANGER
                })
              }
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)

            Text(`${ChannelStrings.presenceLabel(this.item.presenceStatus, this.appLangCode)} · ${this.item.subtitle}`)
              .fontSize(11.5)
              .fontColor(this.palette().textSub)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
          }
          .layoutWeight(1)
          .alignItems(HorizontalAlign.Start)
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        Flex({ wrap: FlexWrap.Wrap, justifyContent: FlexAlign.Start }) {
          if (!this.item.isBlocked) {
            Button(ChannelStrings.tr('ch_friend_action_dm', this.appLangCode))
              .height(27)
              .fontSize(11)
              .fontWeight(FontWeight.Medium)
              .fontColor('#FF052E16')
              .backgroundColor(OOPZ_FLUORESCENT_GREEN)
              .borderRadius(999)
              .padding({ left: 10, right: 10 })
              .margin({ right: 6, top: 4 })
              .onClick(() => {
                this.onOpenDmWithFriend(this.item.userId, this.item.displayName);
              })

            if (this.item.canPullToVoice) {
              Button(ChannelStrings.tr('ch_friend_action_pull_voice', this.appLangCode))
                .height(27)
                .fontSize(11)
                .fontWeight(FontWeight.Medium)
                .fontColor(OOPZ_FLUORESCENT_GREEN)
                .backgroundColor(OOPZ_FLUORESCENT_GREEN_SOFT)
                .borderRadius(999)
                .padding({ left: 10, right: 10 })
                .margin({ right: 6, top: 4 })
                .onClick(() => {
                  this.onPullFriendToVoice(this.item.userId, this.item.displayName);
                })
            }

            Button(ChannelStrings.tr('ch_friend_action_voice_call', this.appLangCode))
              .height(27)
              .fontSize(11)
              .fontColor(this.palette().accent)
              .backgroundColor(this.palette().accentSoft)
              .borderRadius(999)
              .padding({ left: 10, right: 10 })
              .margin({ right: 6, top: 4 })
              .onClick(() => {
                this.onStartDirectCall(this.item.userId, this.item.displayName, CallType.AUDIO);
              })

            Button(ChannelStrings.tr('ch_friend_action_video_call', this.appLangCode))
              .height(27)
              .fontSize(11)
              .fontColor(this.palette().text)
              .backgroundColor(this.palette().surfaceAlt)
              .borderRadius(999)
              .padding({ left: 10, right: 10 })
              .margin({ right: 6, top: 4 })
              .onClick(() => {
                this.onStartDirectCall(this.item.userId, this.item.displayName, CallType.VIDEO);
              })

            Button(
              ChannelStrings.tr(
                this.item.isIntimate ? 'ch_friend_action_intimate_off' : 'ch_friend_action_intimate_on',
                this.appLangCode
              )
            )
              .height(27)
              .fontSize(11)
              .fontColor(this.palette().textSub)
              .backgroundColor(this.palette().surfaceAlt)
              .borderRadius(999)
              .padding({ left: 10, right: 10 })
              .margin({ right: 6, top: 4 })
              .onClick(() => {
                this.onToggleIntimate(this.item.userId, !this.item.isIntimate);
              })
          }

          Button(
            ChannelStrings.tr(
              this.item.isBlocked ? 'ch_friend_action_unblock' : 'ch_friend_action_block',
              this.appLangCode
            )
          )
            .height(27)
            .fontSize(11)
            .fontColor(this.palette().danger)
            .backgroundColor(this.palette().dangerSoft)
            .borderRadius(999)
            .padding({ left: 10, right: 10 })
            .margin({ top: 4 })
            .onClick(() => {
              this.onToggleBlocked(this.item.userId, !this.item.isBlocked);
            })
        }
        .width('100%')
      }
      .width('100%')
      .padding(12)
      .borderRadius(14)
      .backgroundColor(cardGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
      .border({ width: 1, color: effectiveGlassBorder(this.palette(), this.effectMode) })
      .onClick(() => {
        if (!this.item.isBlocked) {
          this.onOpenDmWithFriend(this.item.userId, this.item.displayName);
        }
      })
    }
  }
}
