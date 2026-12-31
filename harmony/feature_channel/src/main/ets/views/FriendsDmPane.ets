// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  APP_LANGUAGE_STORAGE_KEY,
  AppStrings,
  AppearanceMode,
  CallType,
  DmThread
} from 'core_model';
import {
  AvatarCircle,
  COHAVORA_EFFECT_KEY,
  COHAVORA_IS_EXPANDED_LAYOUT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  CohavoraCard,
  CohavoraPalette,
  CohavoraPrimaryButton,
  inputGlass,
  paletteForMode,
  topBarGradientColors
} from 'core_designsystem';
import { ChannelFriendsLazyModel, ChannelMessageLazyModel, DmThreadLazyModel } from '../ChannelLazyModels';
import { ChannelStrings } from '../ChannelStrings';
import {
  ChannelFriendRowItem,
  ChannelMessageRowItem,
  DmThreadRowItem,
  FriendFilterKind,
  OOPZ_FLUORESCENT_GREEN,
  OOPZ_FLUORESCENT_GREEN_SOFT,
  OOPZ_LIVE_RED,
  channelFriendRowRenderKey,
  channelMessageRowRenderKey,
  dmThreadRowRenderKey
} from '../ChannelTypes';
import { ChannelMessageRowDelegate } from '../delegates/ChannelMessageRowDelegate';
import { ChannelFriendRowDelegate, DmThreadRowDelegate } from '../delegates/DmAndFriendsDelegates';

@Component
export struct FriendsDmSidebarView {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'nebula';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop selfNickname: string = '';
  @Prop selfUserId: string = '';
  @Prop searchQuery: string = '';
  @Prop activeFilter: FriendFilterKind = FriendFilterKind.ONLINE;
  @Prop pendingRequestCount: number = 0;
  @Prop showAddFriendBar: boolean = false;
  dmThreadsModel: DmThreadLazyModel = new DmThreadLazyModel();

  onCopySelfTag: () => void = () => {};
  onOpenQuickSwitcher: () => void = () => {};
  onSearchQueryChange: (q: string) => void = (_q: string) => {};
  onSelectFilter: (f: FriendFilterKind) => void = (_f: FriendFilterKind) => {};
  onToggleAddFriend: () => void = () => {};
  onSelectDmThread: (threadId: string, peerUserId: string) => void = (_t: string, _p: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private formattedSelfHandle(): string {
    const nick: string = this.selfNickname.trim().length > 0 ? this.selfNickname.trim() : 'Cohavora';
    const suffix: string = this.selfUserId.trim().length > 4
      ? this.selfUserId.trim().slice(-4)
      : this.selfUserId.trim();
    return suffix.length > 0 ? `${nick}#${suffix}` : nick;
  }

  @Builder
  private renderFilterRow(
    filter: FriendFilterKind,
    labelKey: string,
    badgeCount: number = 0
  ) {
    Row({ space: 8 }) {
      Text(ChannelStrings.tr(labelKey, this.appLangCode))
        .fontSize(13)
        .fontWeight(this.activeFilter === filter && !this.showAddFriendBar ? FontWeight.Bold : FontWeight.Medium)
        .fontColor(
          this.activeFilter === filter && !this.showAddFriendBar
            ? OOPZ_FLUORESCENT_GREEN
            : this.palette().textSub
        )
        .layoutWeight(1)

      if (badgeCount > 0) {
        Text(badgeCount > 99 ? '99+' : `${badgeCount}`)
          .fontSize(10)
          .fontWeight(FontWeight.Bold)
          .fontColor('#FFFFFFFF')
          .padding({ left: 5, right: 5, top: 1, bottom: 1 })
          .borderRadius(999)
          .backgroundColor(OOPZ_LIVE_RED)
      }
    }
    .width('100%')
    .padding({ left: 10, right: 10, top: 7, bottom: 7 })
    .borderRadius(9)
    .backgroundColor(
      this.activeFilter === filter && !this.showAddFriendBar
        ? OOPZ_FLUORESCENT_GREEN_SOFT
        : 'transparent'
    )
    .accessibilityText(ChannelStrings.tr(labelKey, this.appLangCode))
    .onClick(() => {
      this.onSelectFilter(filter);
    })
  }

  build() {
    Column({ space: 8 }) {
      // Top user nickname#code & quick switcher button
      Row({ space: 8 }) {
        Column({ space: 2 }) {
          Text(this.formattedSelfHandle())
            .fontSize(14.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
          Text(`ID: ${this.selfUserId}`)
            .fontSize(10.5)
            .fontColor(this.palette().textMuted)
            .maxLines(1)
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)
        .accessibilityText(this.formattedSelfHandle())
        .onClick(() => {
          this.onCopySelfTag();
        })

        Button() {
          SymbolGlyph($r('sys.symbol.magnifyingglass'))
            .fontSize(15)
            .fontColor([this.palette().textSub])
            .accessibilityLevel('no')
        }
        .width(30)
        .height(30)
        .borderRadius(8)
        .backgroundColor(this.palette().surfaceAlt)
        .accessibilityText(ChannelStrings.tr('ch_rail_quick_switcher', this.appLangCode))
        .onClick(() => {
          this.onOpenQuickSwitcher();
        })
      }
      .width('100%')
      .padding({ left: 12, right: 10, top: 10, bottom: 4 })
      .alignItems(VerticalAlign.Center)

      // Quick search box
      Row({ space: 6 }) {
        SymbolGlyph($r('sys.symbol.magnifyingglass'))
          .fontSize(13)
          .fontColor([this.palette().textMuted])
          .accessibilityLevel('no')
        TextInput({
          text: this.searchQuery,
          placeholder: ChannelStrings.tr('ch_search_quick_placeholder', this.appLangCode)
        })
          .height(32)
          .fontSize(12)
          .fontColor(this.palette().text)
          .placeholderColor(this.palette().textMuted)
          .backgroundColor('transparent')
          .padding(0)
          .layoutWeight(1)
          .onChange((val: string) => {
            this.onSearchQueryChange(val);
          })
      }
      .width('100%')
      .padding({ left: 10, right: 10 })
      .margin({ left: 10, right: 10 })
      .borderRadius(9)
      .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))

      // 5 Friend Filter Pills + Add Friend
      Column({ space: 2 }) {
        this.renderFilterRow(FriendFilterKind.ONLINE, 'ch_friends_filter_online')
        this.renderFilterRow(FriendFilterKind.ALL, 'ch_friends_filter_all')
        this.renderFilterRow(FriendFilterKind.INTIMATE, 'ch_friends_filter_intimate')
        this.renderFilterRow(FriendFilterKind.REQUESTS, 'ch_friends_filter_requests', this.pendingRequestCount)
        this.renderFilterRow(FriendFilterKind.BLOCKED, 'ch_friends_filter_blocked')

        Button() {
          Row({ space: 6 }) {
            SymbolGlyph($r('sys.symbol.person_badge_plus'))
              .fontSize(13.5)
              .fontColor([this.showAddFriendBar ? '#FF052E16' : OOPZ_FLUORESCENT_GREEN])
              .accessibilityLevel('no')
            Text(ChannelStrings.tr('ch_friends_add_btn', this.appLangCode))
              .fontSize(12.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.showAddFriendBar ? '#FF052E16' : OOPZ_FLUORESCENT_GREEN)
          }
        }
        .width('100%')
        .height(32)
        .margin({ top: 4 })
        .borderRadius(9)
        .backgroundColor(this.showAddFriendBar ? OOPZ_FLUORESCENT_GREEN : OOPZ_FLUORESCENT_GREEN_SOFT)
        .accessibilityText(ChannelStrings.tr('ch_friends_add_btn', this.appLangCode))
        .onClick(() => {
          this.onToggleAddFriend();
        })
      }
      .width('100%')
      .padding({ left: 10, right: 10 })

      Divider().color(this.palette().border).margin({ left: 10, right: 10 })

      Text(ChannelStrings.tr('ch_friends_dm_section', this.appLangCode))
        .fontSize(11)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.palette().textMuted)
        .width('100%')
        .padding({ left: 12, right: 12 })

      // Direct Messages MVD LazyForEach List
      List({ space: 2 }) {
        LazyForEach(
          this.dmThreadsModel,
          (row: DmThreadRowItem) => {
            ListItem() {
              DmThreadRowDelegate({
                item: row,
                onSelectThread: (tid: string, pid: string) => {
                  this.onSelectDmThread(tid, pid);
                }
              })
            }
          },
          (row: DmThreadRowItem) => dmThreadRowRenderKey(row)
        )
      }
      .width('100%')
      .layoutWeight(1)
      .padding({ left: 8, right: 8, bottom: 6 })
      .scrollBar(BarState.Off)
      .edgeEffect(EdgeEffect.Spring)
      .cachedCount(6)
    }
    .width('100%')
    .layoutWeight(1)
  }
}

@Component
export struct FriendsDmCenterView {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'nebula';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(COHAVORA_IS_EXPANDED_LAYOUT_KEY) isExpandedLayout: boolean = false;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop isDmChatMode: boolean = false;
  @Prop activeFilter: FriendFilterKind = FriendFilterKind.ONLINE;
  @Prop showAddFriendBar: boolean = false;
  @Prop selectedDmThread: DmThread | null = null;
  @Prop voiceConnected: boolean = false;
  @Prop settingsPendingRestart: boolean = false;

  friendsModel: ChannelFriendsLazyModel = new ChannelFriendsLazyModel();
  dmMessagesModel: ChannelMessageLazyModel = new ChannelMessageLazyModel();

  @State private friendAccountDraft: string = '';
  @State private friendGreetingDraft: string = '';
  @State private sendingFriendRequest: boolean = false;
  @State private dmTextDraft: string = '';

  onOpenCompactSidebar: () => void = () => {};
  onOpenSettings: () => void = () => {};
  onRefreshFriends: () => void = () => {};
  onSendFriendRequest: (target: string, greeting: string) => Promise<boolean> =
    async (_t: string, _g: string): Promise<boolean> => false;
  onRespondFriendRequest: (requestId: string, accept: boolean) => void = (_r: string, _a: boolean) => {};
  onOpenDmWithFriend: (userId: string) => void = (_u: string) => {};
  onPullFriendToVoice: (userId: string) => void = (_u: string) => {};
  onStartDirectCall: (userId: string, name: string, callType: CallType) => void =
    (_u: string, _n: string, _t: CallType) => {};
  onToggleIntimate: (userId: string, nextIntimate: boolean) => void = (_u: string, _i: boolean) => {};
  onToggleBlocked: (userId: string, nextBlocked: boolean) => void = (_u: string, _b: boolean) => {};
  onSendDmText: (content: string, asVoiceInvite: boolean) => void = (_c: string, _inv: boolean) => {};
  onJoinInviteVoice: (guildId: string, channelId: string) => void = (_g: string, _c: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private async submitFriendRequest(): Promise<void> {
    const target = this.friendAccountDraft;
    const greeting = this.friendGreetingDraft;
    if (!target.trim() || this.sendingFriendRequest) return;
    this.sendingFriendRequest = true;
    try {
      if (await this.onSendFriendRequest(target.trim(), greeting.trim()) &&
        this.friendAccountDraft === target && this.friendGreetingDraft === greeting) {
        this.friendAccountDraft = '';
        this.friendGreetingDraft = '';
      }
    } finally {
      this.sendingFriendRequest = false;
    }
  }

  private filterHeaderTitle(): string {
    if (this.activeFilter === FriendFilterKind.ALL) {
      return ChannelStrings.tr('ch_friends_filter_all', this.appLangCode);
    }
    if (this.activeFilter === FriendFilterKind.INTIMATE) {
      return ChannelStrings.tr('ch_friends_filter_intimate', this.appLangCode);
    }
    if (this.activeFilter === FriendFilterKind.REQUESTS) {
      return ChannelStrings.tr('ch_friends_filter_requests', this.appLangCode);
    }
    if (this.activeFilter === FriendFilterKind.BLOCKED) {
      return ChannelStrings.tr('ch_friends_filter_blocked', this.appLangCode);
    }
    return ChannelStrings.tr('ch_friends_filter_online', this.appLangCode);
  }

  build() {
    Column() {
      // Top header bar
      Row({ space: 10 }) {
        if (!this.isExpandedLayout) {
          Button() {
            SymbolGlyph($r('sys.symbol.line_3_horizontal'))
              .fontSize(17)
              .fontColor([this.palette().text])
              .accessibilityLevel('no')
          }
          .width(34)
          .height(34)
          .borderRadius(9)
          .backgroundColor(this.palette().surfaceAlt)
          .accessibilityText(ChannelStrings.tr('ch_compact_back_nav', this.appLangCode))
          .onClick(() => {
            this.onOpenCompactSidebar();
          })
        }

        if (this.isDmChatMode && this.selectedDmThread !== null) {
          AvatarCircle({
            displayName: this.selectedDmThread.peerNickname,
            sizeVp: 32,
            highlighted: this.selectedDmThread.online
          })
          Column({ space: 1 }) {
            Text(this.selectedDmThread.peerNickname)
              .fontSize(15.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .maxLines(1)
            if (this.selectedDmThread.peerSignature.trim().length > 0) {
              Text(this.selectedDmThread.peerSignature)
                .fontSize(11)
                .fontColor(this.palette().textSub)
                .maxLines(1)
            }
          }
          .layoutWeight(1)
          .alignItems(HorizontalAlign.Start)

          if (!this.selectedDmThread.isSystem && this.selectedDmThread.peerUserId.length > 0) {
            if (this.voiceConnected) {
              Button(ChannelStrings.tr('ch_friend_action_pull_voice', this.appLangCode))
                .height(30)
                .fontSize(11)
                .fontWeight(FontWeight.Bold)
                .fontColor('#FF052E16')
                .backgroundColor(OOPZ_FLUORESCENT_GREEN)
                .borderRadius(999)
                .padding({ left: 10, right: 10 })
                .onClick(() => {
                  if (this.selectedDmThread !== null) {
                    this.onPullFriendToVoice(this.selectedDmThread.peerUserId);
                  }
                })
            }

            Button(ChannelStrings.tr('ch_friend_action_voice_call', this.appLangCode))
              .height(30)
              .fontSize(11)
              .fontColor(this.palette().accent)
              .backgroundColor(this.palette().accentSoft)
              .borderRadius(999)
              .padding({ left: 10, right: 10 })
              .onClick(() => {
                if (this.selectedDmThread !== null) {
                  this.onStartDirectCall(
                    this.selectedDmThread.peerUserId,
                    this.selectedDmThread.peerNickname,
                    CallType.AUDIO
                  );
                }
              })

            Button() {
              SymbolGlyph($r('sys.symbol.video_fill'))
                .fontSize(15)
                .fontColor([this.palette().text])
                .accessibilityLevel('no')
            }
            .width(32)
            .height(30)
            .borderRadius(9)
            .backgroundColor(this.palette().surfaceAlt)
            .accessibilityText(ChannelStrings.tr('ch_friend_action_video_call', this.appLangCode))
            .onClick(() => {
              if (this.selectedDmThread !== null) {
                this.onStartDirectCall(
                  this.selectedDmThread.peerUserId,
                  this.selectedDmThread.peerNickname,
                  CallType.VIDEO
                );
              }
            })
          }
        } else {
          SymbolGlyph($r('sys.symbol.person_2_fill'))
            .fontSize(18)
            .fontColor([OOPZ_FLUORESCENT_GREEN])
            .accessibilityLevel('no')

          Text(`${ChannelStrings.tr('ch_friends_header_title', this.appLangCode)} · ${this.filterHeaderTitle()}`)
            .fontSize(16)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .layoutWeight(1)
            .maxLines(1)

          Button() {
            SymbolGlyph($r('sys.symbol.arrow_clockwise'))
              .fontSize(15)
              .fontColor([this.palette().textSub])
              .accessibilityLevel('no')
          }
          .width(32)
          .height(32)
          .borderRadius(9)
          .backgroundColor(this.palette().surfaceAlt)
          .accessibilityText(AppStrings.get('action_retry'))
          .onClick(() => {
            this.onRefreshFriends();
          })
        }

        // Settings gear icon (with pending-restart dot when applicable)
        Stack({ alignContent: Alignment.TopEnd }) {
          Button() {
            SymbolGlyph($r('sys.symbol.gearshape_fill'))
              .fontSize(16)
              .fontColor([this.palette().textSub])
              .accessibilityLevel('no')
          }
          .width(34)
          .height(34)
          .borderRadius(9)
          .backgroundColor(this.palette().surfaceAlt)
          .accessibilityText(ChannelStrings.tr('ch_rail_open_settings', this.appLangCode))
          .onClick(() => {
            this.onOpenSettings();
          })

          if (this.settingsPendingRestart) {
            Circle({ width: 8, height: 8 })
              .fill('#FFF59E0B')
              .offset({ x: -2, y: 2 })
              .accessibilityLevel('no')
          }
        }
      }
      .width('100%')
      .padding({ left: 14, right: 14, top: 10, bottom: 10 })
      .linearGradient({
        angle: 180,
        colors: topBarGradientColors(this.palette(), this.effectMode, this.panelOpacityDelta)
      })
      .alignItems(VerticalAlign.Center)

      if (this.isDmChatMode && this.selectedDmThread !== null) {
        // 1v1 Direct Message Chat Stream (MVD LazyForEach)
        List({ space: 2 }) {
          LazyForEach(
            this.dmMessagesModel,
            (msgRow: ChannelMessageRowItem) => {
              ListItem() {
                ChannelMessageRowDelegate({
                  item: msgRow,
                  isDmMode: true,
                  onJoinInviteVoice: (gid: string, cid: string) => {
                    this.onJoinInviteVoice(gid, cid);
                  }
                })
              }
            },
            (msgRow: ChannelMessageRowItem) => channelMessageRowRenderKey(msgRow)
          )
        }
        .width('100%')
        .layoutWeight(1)
        .padding({ top: 8, bottom: 8 })
        .scrollBar(BarState.Off)
        .edgeEffect(EdgeEffect.Spring)
        .cachedCount(8)

        if (!this.selectedDmThread.isSystem) {
          Row({ space: 8 }) {
            if (this.voiceConnected) {
              Button() {
                SymbolGlyph($r('sys.symbol.speaker_wave_3_fill'))
                  .fontSize(16)
                  .fontColor([OOPZ_FLUORESCENT_GREEN])
                  .accessibilityLevel('no')
              }
              .width(38)
              .height(38)
              .borderRadius(10)
              .backgroundColor(OOPZ_FLUORESCENT_GREEN_SOFT)
              .accessibilityText(ChannelStrings.tr('ch_dm_send_voice_invite', this.appLangCode))
              .onClick(() => {
                this.onSendDmText('', true);
              })
            }

            TextInput({
              text: this.dmTextDraft,
              placeholder: ChannelStrings.fmt(
                'ch_dm_input_placeholder',
                this.appLangCode,
                this.selectedDmThread.peerNickname
              )
            })
              .height(38)
              .fontSize(13.5)
              .fontColor(this.palette().text)
              .placeholderColor(this.palette().textMuted)
              .borderRadius(10)
              .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
              .layoutWeight(1)
              .onChange((val: string) => {
                this.dmTextDraft = val;
              })
              .onSubmit(() => {
                const text: string = this.dmTextDraft.trim();
                if (text.length > 0) {
                  this.dmTextDraft = '';
                  this.onSendDmText(text, false);
                }
              })

            Button() {
              SymbolGlyph($r('sys.symbol.paperplane'))
                .fontSize(16)
                .fontColor(['#FF052E16'])
                .accessibilityLevel('no')
            }
            .width(40)
            .height(38)
            .borderRadius(10)
            .backgroundColor(OOPZ_FLUORESCENT_GREEN)
            .accessibilityText(ChannelStrings.tr('ch_text_send_btn', this.appLangCode))
            .onClick(() => {
              const text: string = this.dmTextDraft.trim();
              if (text.length > 0) {
                this.dmTextDraft = '';
                this.onSendDmText(text, false);
              }
            })
          }
          .width('100%')
          .padding({ left: 14, right: 14, top: 8, bottom: 12 })
          .alignItems(VerticalAlign.Center)
        }
      } else {
        // Add Friend Composer Card (when toggled on)
        if (this.showAddFriendBar) {
          Column() {
            CohavoraCard({ cardPadding: 14, cardRadius: 16 }) {
              Column({ space: 8 }) {
                Text(ChannelStrings.tr('ch_friends_add_btn', this.appLangCode))
                  .fontSize(14)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().text)
                  .width('100%')

                TextInput({
                  text: this.friendAccountDraft,
                  placeholder: ChannelStrings.tr('ch_friends_add_placeholder', this.appLangCode)
                })
                  .width('100%')
                  .height(38)
                  .fontSize(13)
                  .borderRadius(10)
                  .backgroundColor(this.palette().surfaceAlt)
                  .fontColor(this.palette().text)
                  .onChange((val: string) => {
                    this.friendAccountDraft = val;
                  })

                TextInput({
                  text: this.friendGreetingDraft,
                  placeholder: ChannelStrings.tr('ch_friends_greeting_placeholder', this.appLangCode)
                })
                  .width('100%')
                  .height(36)
                  .fontSize(12.5)
                  .borderRadius(10)
                  .backgroundColor(this.palette().surfaceAlt)
                  .fontColor(this.palette().text)
                  .onChange((val: string) => {
                    this.friendGreetingDraft = val;
                  })

                CohavoraPrimaryButton({
                  label: ChannelStrings.tr('ch_friends_send_req_btn', this.appLangCode),
                  enabledState: !this.sendingFriendRequest && this.friendAccountDraft.trim().length > 0,
                  onAction: () => {
                    this.submitFriendRequest();
                  }
                })
              }
              .width('100%')
            }
          }
          .width('100%')
          .padding({ left: 14, right: 14, top: 10 })
        }

        // Filtered Friends / Pending Requests MVD List
        List({ space: 8 }) {
          LazyForEach(
            this.friendsModel,
            (friendRow: ChannelFriendRowItem) => {
              ListItem() {
                ChannelFriendRowDelegate({
                  item: friendRow,
                  onOpenDmWithFriend: (uid: string, _name: string) => {
                    this.onOpenDmWithFriend(uid);
                  },
                  onPullFriendToVoice: (uid: string, _name: string) => {
                    this.onPullFriendToVoice(uid);
                  },
                  onStartDirectCall: (uid: string, name: string, callType: CallType) => {
                    this.onStartDirectCall(uid, name, callType);
                  },
                  onToggleIntimate: (uid: string, nextIntimate: boolean) => {
                    this.onToggleIntimate(uid, nextIntimate);
                  },
                  onToggleBlocked: (uid: string, nextBlocked: boolean) => {
                    this.onToggleBlocked(uid, nextBlocked);
                  },
                  onRespondRequest: (reqId: string, accept: boolean) => {
                    this.onRespondFriendRequest(reqId, accept);
                  }
                })
              }
            },
            (friendRow: ChannelFriendRowItem) => channelFriendRowRenderKey(friendRow)
          )
        }
        .width('100%')
        .layoutWeight(1)
        .padding({ left: 14, right: 14, top: 10, bottom: 14 })
        .scrollBar(BarState.Off)
        .edgeEffect(EdgeEffect.Spring)
        .cachedCount(6)
      }
    }
    .width('100%')
    .height('100%')
  }
}
