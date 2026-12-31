// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  APP_LANGUAGE_STORAGE_KEY,
  AppStrings,
  AppearanceMode,
  GuildChannel
} from 'core_model';
import {
  COHAVORA_EFFECT_KEY,
  COHAVORA_IS_EXPANDED_LAYOUT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  CohavoraPalette,
  cardAltGlass,
  effectiveGlassBorder,
  inputGlass,
  paletteForMode,
  topBarGradientColors
} from 'core_designsystem';
import { ChannelMessageLazyModel, GuildMemberRosterLazyModel } from '../ChannelLazyModels';
import { ChannelStrings } from '../ChannelStrings';
import {
  ChannelMessageRowItem,
  GuildMemberRosterRowItem,
  OOPZ_FLUORESCENT_GREEN,
  OOPZ_FLUORESCENT_GREEN_SOFT,
  channelMessageRowRenderKey,
  guildRosterRowRenderKey
} from '../ChannelTypes';
import { ReplyDraftTarget } from '../ChannelWorkspaceController';
import { ChannelMessageRowDelegate } from '../delegates/ChannelMessageRowDelegate';
import { GuildMemberRowDelegate } from '../delegates/GuildMemberRowDelegate';

/**
 * Fig 1 Text Channel View:
 * - Header with #channelName, topic, and right toolbar (Search, Pinned, Create Invite, Member Roster Toggle, Settings)
 * - MVD ChannelMessageLazyModel + ChannelMessageRowDelegate message stream
 * - Optional Pinned / Search overlay panel
 * - Collapsible right-side GuildMemberRosterLazyModel + GuildMemberRowDelegate online/offline roster
 */
@Component
export struct TextChannelStageView {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'nebula';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(COHAVORA_IS_EXPANDED_LAYOUT_KEY) isExpandedLayout: boolean = false;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop channel: GuildChannel | null = null;
  @Prop rosterVisible: boolean = true;
  @Prop voiceConnected: boolean = false;
  @Prop replyDraft: ReplyDraftTarget | null = null;
  @Prop overlayMode: 'none' | 'pins' | 'search' = 'none';
  @Prop searchKeyword: string = '';
  @Prop overlayLoading: boolean = false;
  @Prop settingsPendingRestart: boolean = false;

  messagesModel: ChannelMessageLazyModel = new ChannelMessageLazyModel();
  overlayMessagesModel: ChannelMessageLazyModel = new ChannelMessageLazyModel();
  rosterModel: GuildMemberRosterLazyModel = new GuildMemberRosterLazyModel();

  @State private draftText: string = '';
  @State private searchDraft: string = '';
  @State private compactRosterDrawerOpen: boolean = false;

  onOpenCompactSidebar: () => void = () => {};
  onOpenSettings: () => void = () => {};
  onOpenSearch: () => void = () => {};
  onOpenPins: () => void = () => {};
  onCloseOverlay: () => void = () => {};
  onRunSearch: (keyword: string) => void = (_k: string) => {};
  onCreateInvite: () => void = () => {};
  onToggleRoster: () => void = () => {};
  onSendMessage: (content: string) => void = (_c: string) => {};
  onPostVoiceInviteCard: () => void = () => {};
  onSetReplyDraft: (draft: ReplyDraftTarget | null) => void = (_d: ReplyDraftTarget | null) => {};
  onToggleReaction: (messageId: string, emoji: string, currentlyMe: boolean) => void =
    (_m: string, _e: string, _me: boolean) => {};
  onTogglePin: (messageId: string, nextPinned: boolean) => void = (_m: string, _p: boolean) => {};
  onDeleteMessage: (messageId: string) => void = (_m: string) => {};
  onJoinInviteVoice: (guildId: string, channelId: string) => void = (_g: string, _c: string) => {};
  onOpenMemberMenu: (userId: string, activeVoiceChannelId: string) => void = (_u: string, _c: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private channelName(): string {
    return this.channel !== null ? this.channel.name : 'general';
  }

  build() {
    Column() {
      // Top Toolbar
      Row({ space: 8 }) {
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

        Text('#')
          .fontSize(19)
          .fontWeight(FontWeight.Bold)
          .fontColor(OOPZ_FLUORESCENT_GREEN)

        Column({ space: 1 }) {
          Text(this.channelName())
            .fontSize(15.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .maxLines(1)
          Text(
            this.channel !== null && this.channel.topic.trim().length > 0
              ? this.channel.topic
              : ChannelStrings.fmt('ch_text_topic_empty', this.appLangCode, this.channelName())
          )
            .fontSize(11)
            .fontColor(this.palette().textSub)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)

        // Right Toolbar buttons
        Button() {
          SymbolGlyph($r('sys.symbol.magnifyingglass'))
            .fontSize(15)
            .fontColor([this.overlayMode === 'search' ? OOPZ_FLUORESCENT_GREEN : this.palette().textSub])
            .accessibilityLevel('no')
        }
        .width(32)
        .height(32)
        .borderRadius(8)
        .backgroundColor(this.overlayMode === 'search' ? OOPZ_FLUORESCENT_GREEN_SOFT : this.palette().surfaceAlt)
        .accessibilityText(ChannelStrings.tr('ch_text_search_btn', this.appLangCode))
        .onClick(() => {
          if (this.overlayMode === 'search') {
            this.onCloseOverlay();
          } else {
            this.searchDraft = '';
            this.onOpenSearch();
          }
        })

        Button() {
          SymbolGlyph($r('sys.symbol.doc_plaintext'))
            .fontSize(15)
            .fontColor([this.overlayMode === 'pins' ? OOPZ_FLUORESCENT_GREEN : this.palette().textSub])
            .accessibilityLevel('no')
        }
        .width(32)
        .height(32)
        .borderRadius(8)
        .backgroundColor(this.overlayMode === 'pins' ? OOPZ_FLUORESCENT_GREEN_SOFT : this.palette().surfaceAlt)
        .accessibilityText(ChannelStrings.tr('ch_text_pins_btn', this.appLangCode))
        .onClick(() => {
          if (this.overlayMode === 'pins') {
            this.onCloseOverlay();
          } else {
            this.onOpenPins();
          }
        })

        Button() {
          SymbolGlyph($r('sys.symbol.person_badge_plus'))
            .fontSize(15)
            .fontColor([this.palette().textSub])
            .accessibilityLevel('no')
        }
        .width(32)
        .height(32)
        .borderRadius(8)
        .backgroundColor(this.palette().surfaceAlt)
        .accessibilityText(ChannelStrings.tr('ch_text_invite_btn', this.appLangCode))
        .onClick(() => {
          this.onCreateInvite();
        })

        Button() {
          SymbolGlyph($r('sys.symbol.person_2_fill'))
            .fontSize(15)
            .fontColor([
              (this.isExpandedLayout ? this.rosterVisible : this.compactRosterDrawerOpen)
                ? OOPZ_FLUORESCENT_GREEN
                : this.palette().textSub
            ])
            .accessibilityLevel('no')
        }
        .width(32)
        .height(32)
        .borderRadius(8)
        .backgroundColor(
          (this.isExpandedLayout ? this.rosterVisible : this.compactRosterDrawerOpen)
            ? OOPZ_FLUORESCENT_GREEN_SOFT
            : this.palette().surfaceAlt
        )
        .accessibilityText(ChannelStrings.tr('ch_text_roster_toggle', this.appLangCode))
        .onClick(() => {
          if (this.isExpandedLayout) {
            this.onToggleRoster();
          } else {
            this.compactRosterDrawerOpen = !this.compactRosterDrawerOpen;
          }
        })

        Stack({ alignContent: Alignment.TopEnd }) {
          Button() {
            SymbolGlyph($r('sys.symbol.gearshape_fill'))
              .fontSize(15)
              .fontColor([this.palette().textSub])
              .accessibilityLevel('no')
          }
          .width(32)
          .height(32)
          .borderRadius(8)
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
      .border({ width: { bottom: 1 }, color: this.palette().border })
      .alignItems(VerticalAlign.Center)

      // Center Message Stream + Optional Right Member Roster (Expanded Side Panel / Compact Slide-Over Drawer)
      Stack({ alignContent: Alignment.End }) {
        Row() {
        Column() {
          if (this.overlayMode !== 'none') {
            Column({ space: 8 }) {
              Row({ space: 8 }) {
                Text(
                  ChannelStrings.tr(
                    this.overlayMode === 'pins' ? 'ch_text_pins_title' : 'ch_text_search_results_title',
                    this.appLangCode
                  )
                )
                  .fontSize(13)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(OOPZ_FLUORESCENT_GREEN)
                  .layoutWeight(1)

                Button() {
                  SymbolGlyph($r('sys.symbol.xmark'))
                    .fontSize(13)
                    .fontColor([this.palette().textSub])
                    .accessibilityLevel('no')
                }
                .width(26)
                .height(26)
                .borderRadius(6)
                .backgroundColor(this.palette().surface)
                .accessibilityText(AppStrings.get('action_close'))
                .onClick(() => {
                  this.onCloseOverlay();
                })
              }
              .width('100%')
              .alignItems(VerticalAlign.Center)

              if (this.overlayMode === 'search') {
                Row({ space: 8 }) {
                  TextInput({
                    text: this.searchDraft,
                    placeholder: ChannelStrings.tr('ch_text_search_placeholder', this.appLangCode)
                  })
                    .height(34)
                    .fontSize(12.5)
                    .fontColor(this.palette().text)
                    .borderRadius(8)
                    .backgroundColor(this.palette().surface)
                    .layoutWeight(1)
                    .onChange((val: string) => {
                      this.searchDraft = val;
                    })
                    .onSubmit(() => {
                      this.onRunSearch(this.searchDraft);
                    })

                  Button(ChannelStrings.tr('ch_text_search_btn', this.appLangCode))
                    .height(34)
                    .fontSize(11.5)
                    .fontWeight(FontWeight.Bold)
                    .fontColor('#FF052E16')
                    .backgroundColor(OOPZ_FLUORESCENT_GREEN)
                    .borderRadius(8)
                    .padding({ left: 10, right: 10 })
                    .onClick(() => {
                      this.onRunSearch(this.searchDraft);
                    })
                }
                .width('100%')
              }

              List({ space: 2 }) {
                LazyForEach(
                  this.overlayMessagesModel,
                  (row: ChannelMessageRowItem) => {
                    ListItem() {
                      ChannelMessageRowDelegate({
                        item: row,
                        isDmMode: false,
                        onReplyMessage: (mid: string, sName: string, prev: string) => {
                          this.onSetReplyDraft({ messageId: mid, senderName: sName, preview: prev });
                        },
                        onToggleReaction: (mid: string, emoji: string, me: boolean) => {
                          this.onToggleReaction(mid, emoji, me);
                        },
                        onTogglePin: (mid: string, nextPinned: boolean) => {
                          this.onTogglePin(mid, nextPinned);
                        },
                        onDeleteMessage: (mid: string) => {
                          this.onDeleteMessage(mid);
                        },
                        onJoinInviteVoice: (gid: string, cid: string) => {
                          this.onJoinInviteVoice(gid, cid);
                        },
                        onTapSenderAvatar: (uid: string) => {
                          this.onOpenMemberMenu(uid, '');
                        }
                      })
                    }
                  },
                  (row: ChannelMessageRowItem) => channelMessageRowRenderKey(row)
                )
              }
              .width('100%')
              .constraintSize({ maxHeight: 220 })
              .scrollBar(BarState.Off)
            }
            .width('100%')
            .padding(12)
            .backgroundColor(cardAltGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
            .border({ width: { bottom: 1 }, color: effectiveGlassBorder(this.palette(), this.effectMode) })
          }

          // Primary Channel Message Stream (MVD LazyForEach)
          List({ space: 2 }) {
            LazyForEach(
              this.messagesModel,
              (row: ChannelMessageRowItem) => {
                ListItem() {
                  ChannelMessageRowDelegate({
                    item: row,
                    isDmMode: false,
                    onReplyMessage: (mid: string, sName: string, prev: string) => {
                      this.onSetReplyDraft({ messageId: mid, senderName: sName, preview: prev });
                    },
                    onToggleReaction: (mid: string, emoji: string, me: boolean) => {
                      this.onToggleReaction(mid, emoji, me);
                    },
                    onTogglePin: (mid: string, nextPinned: boolean) => {
                      this.onTogglePin(mid, nextPinned);
                    },
                    onDeleteMessage: (mid: string) => {
                      this.onDeleteMessage(mid);
                    },
                    onJoinInviteVoice: (gid: string, cid: string) => {
                      this.onJoinInviteVoice(gid, cid);
                    },
                    onTapSenderAvatar: (uid: string) => {
                      this.onOpenMemberMenu(uid, '');
                    }
                  })
                }
              },
              (row: ChannelMessageRowItem) => channelMessageRowRenderKey(row)
            )
          }
          .width('100%')
          .layoutWeight(1)
          .padding({ top: 6, bottom: 6 })
          .scrollBar(BarState.Off)
          .edgeEffect(EdgeEffect.Spring)
          .cachedCount(10)

          // Reply Quote Draft Bar
          if (this.replyDraft !== null) {
            Row({ space: 8 }) {
              Text(
                ChannelStrings.fmt(
                  'ch_msg_reply_prefix',
                  this.appLangCode,
                  this.replyDraft.senderName,
                  this.replyDraft.preview
                )
              )
                .fontSize(11.5)
                .fontColor(OOPZ_FLUORESCENT_GREEN)
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })
                .layoutWeight(1)

              Button() {
                SymbolGlyph($r('sys.symbol.xmark'))
                  .fontSize(12)
                  .fontColor([this.palette().textSub])
                  .accessibilityLevel('no')
              }
              .width(24)
              .height(24)
              .borderRadius(6)
              .backgroundColor('transparent')
              .accessibilityText(ChannelStrings.tr('ch_msg_cancel_reply', this.appLangCode))
              .onClick(() => {
                this.onSetReplyDraft(null);
              })
            }
            .width('100%')
            .padding({ left: 14, right: 14, top: 6, bottom: 4 })
            .backgroundColor(this.palette().surfaceAlt)
          }

          // Message Composer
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
              .accessibilityText(ChannelStrings.tr('ch_stage_send_invite_btn', this.appLangCode))
              .onClick(() => {
                this.onPostVoiceInviteCard();
              })
            }

            TextInput({
              text: this.draftText,
              placeholder: ChannelStrings.fmt('ch_text_input_placeholder', this.appLangCode, this.channelName())
            })
              .height(38)
              .fontSize(13.5)
              .fontColor(this.palette().text)
              .placeholderColor(this.palette().textMuted)
              .borderRadius(10)
              .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
              .layoutWeight(1)
              .onChange((val: string) => {
                this.draftText = val;
              })
              .onSubmit(() => {
                const text: string = this.draftText.trim();
                if (text.length > 0) {
                  this.draftText = '';
                  this.onSendMessage(text);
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
              const text: string = this.draftText.trim();
              if (text.length > 0) {
                this.draftText = '';
                this.onSendMessage(text);
              }
            })
          }
          .width('100%')
          .padding({ left: 14, right: 14, top: 8, bottom: 12 })
          .alignItems(VerticalAlign.Center)
        }
        .layoutWeight(1)
        .height('100%')

        // Collapsible Right Member Roster (Online / Offline groups via MVD LazyForEach)
        if (this.rosterVisible && this.isExpandedLayout) {
          Column() {
            List({ space: 2 }) {
              LazyForEach(
                this.rosterModel,
                (mRow: GuildMemberRosterRowItem) => {
                  ListItem() {
                    GuildMemberRowDelegate({
                      item: mRow,
                      onOpenMemberMenu: (uid: string, activeChId: string) => {
                        this.onOpenMemberMenu(uid, activeChId);
                      }
                    })
                  }
                },
                (mRow: GuildMemberRosterRowItem) => guildRosterRowRenderKey(mRow)
              )
            }
            .width('100%')
            .height('100%')
            .padding({ top: 6, bottom: 12 })
            .scrollBar(BarState.Off)
            .edgeEffect(EdgeEffect.Spring)
            .cachedCount(10)
          }
          .width(226)
          .height('100%')
          .backgroundColor(cardAltGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
          .border({
            width: { left: 1 },
            color: effectiveGlassBorder(this.palette(), this.effectMode)
          })
        }
      }
      .width('100%')
      .height('100%')

        // Compact Narrow-Screen Member Roster Slide-Over Drawer (closed by default so chat is unobstructed)
        if (!this.isExpandedLayout && this.compactRosterDrawerOpen) {
          Column()
            .width('100%')
            .height('100%')
            .backgroundColor('#66000000')
            .onClick(() => {
              this.compactRosterDrawerOpen = false;
            })

          Column() {
            Row({ space: 8 }) {
              Text(ChannelStrings.tr('ch_roster_drawer_title', this.appLangCode))
                .fontSize(14)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .layoutWeight(1)

              Button() {
                SymbolGlyph($r('sys.symbol.xmark'))
                  .fontSize(13)
                  .fontColor([this.palette().textSub])
                  .accessibilityLevel('no')
              }
              .width(28)
              .height(28)
              .borderRadius(8)
              .backgroundColor(this.palette().surfaceAlt)
              .accessibilityText(AppStrings.get('action_close'))
              .onClick(() => {
                this.compactRosterDrawerOpen = false;
              })
            }
            .width('100%')
            .padding({ left: 12, right: 10, top: 10, bottom: 8 })
            .border({ width: { bottom: 1 }, color: this.palette().border })
            .alignItems(VerticalAlign.Center)

            List({ space: 2 }) {
              LazyForEach(
                this.rosterModel,
                (mRow: GuildMemberRosterRowItem) => {
                  ListItem() {
                    GuildMemberRowDelegate({
                      item: mRow,
                      onOpenMemberMenu: (uid: string, activeChId: string) => {
                        this.compactRosterDrawerOpen = false;
                        this.onOpenMemberMenu(uid, activeChId);
                      }
                    })
                  }
                },
                (mRow: GuildMemberRosterRowItem) => guildRosterRowRenderKey(mRow)
              )
            }
            .width('100%')
            .layoutWeight(1)
            .padding({ top: 6, bottom: 12 })
            .scrollBar(BarState.Off)
            .edgeEffect(EdgeEffect.Spring)
            .cachedCount(10)
          }
          .width('78%')
          .constraintSize({ maxWidth: 300 })
          .height('100%')
          .backgroundColor(this.palette().surface)
          .border({
            width: { left: 1 },
            color: effectiveGlassBorder(this.palette(), this.effectMode)
          })
        }
      }
      .width('100%')
      .layoutWeight(1)
    }
    .width('100%')
    .height('100%')
  }
}
