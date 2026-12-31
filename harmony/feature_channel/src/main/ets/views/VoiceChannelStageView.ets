// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { KernelTrackSource } from 'core_kernel';
import {
  APP_LANGUAGE_STORAGE_KEY,
  AppStrings,
  AppearanceMode,
  VoiceMemberState
} from 'core_model';
import {
  AvatarCircle,
  COHAVORA_EFFECT_KEY,
  COHAVORA_IS_EXPANDED_LAYOUT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  CohavoraPalette,
  ZoomableShareViewportContainer,
  cardAltGlass,
  cardGlass,
  effectiveGlassBorder,
  inputGlass,
  paletteForMode,
  topBarGradientColors
} from 'core_designsystem';
import { NativeVideoXComponent } from 'core_media';
import { ChannelDualMuteBadges } from '../ChannelGlyphs';
import { ChannelMessageLazyModel, VoiceStageMembersLazyModel } from '../ChannelLazyModels';
import { ChannelStrings } from '../ChannelStrings';
import {
  ChannelMessageRowItem,
  OOPZ_FLUORESCENT_GREEN,
  OOPZ_FLUORESCENT_GREEN_SOFT,
  OOPZ_LIVE_RED,
  VoiceStageMemberCardItem,
  channelMessageRowRenderKey,
  stageMemberCardRenderKey
} from '../ChannelTypes';
import { ChannelMessageRowDelegate } from '../delegates/ChannelMessageRowDelegate';
import { VoiceStageMemberCardDelegate } from '../delegates/ChannelModalDelegates';

/**
 * Fig 2 Voice & Screen Share Stage View:
 * - Pure Voice Mode: renders centered Dual Hero Cards with ZERO NativeVideoXComponent GPU surfaces mounted!
 * - Video / Screen Share Active Mode: mounts NativeVideoXComponent inside ZoomableShareViewportContainer on-demand
 *   + horizontal member strip.
 * - Bottom bar: bottom-left `< # lastTextChannel` back capsule + `▲ All Members` drawer trigger + collapsible
 *   voice-room temporary text chat.
 */
@Component
export struct VoiceChannelStageView {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'nebula';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(COHAVORA_IS_EXPANDED_LAYOUT_KEY) isExpandedLayout: boolean = false;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop guildName: string = '';
  @Prop channelName: string = '';
  @Prop roomHandle: number = 0;
  @Prop mirrorLocalCamera: boolean = true;
  @Prop hasActiveVideoOrShare: boolean = false;
  @Prop stageVideoParticipantId: string = '';
  @Prop stageVideoTrackSid: string = '';
  @Prop stageVideoIsScreenShare: boolean = false;
  @Prop stageVideoIsLocalCamera: boolean = false;
  @Prop stageVideoTitle: string = '';
  @Prop heroPrimary: VoiceMemberState | null = null;
  @Prop heroSecondary: VoiceMemberState | null = null;
  @Prop memberCount: number = 0;
  @Prop lastTextChannelName: string = '';
  @Prop sideChatVisible: boolean = false;
  @Prop allMembersOpen: boolean = false;
  @Prop settingsPendingRestart: boolean = false;

  stageMembersModel: VoiceStageMembersLazyModel = new VoiceStageMembersLazyModel();
  drawerMembersModel: VoiceStageMembersLazyModel = new VoiceStageMembersLazyModel();
  voiceSideChatModel: ChannelMessageLazyModel = new ChannelMessageLazyModel();

  @State private sideChatDraft: string = '';

  onOpenCompactSidebar: () => void = () => {};
  onOpenSettings: () => void = () => {};
  onBackToLastTextChannel: () => void = () => {};
  onToggleAllMembersDrawer: (open: boolean) => void = (_o: boolean) => {};
  onToggleSideChat: () => void = () => {};
  onPostInviteToTextChannel: () => void = () => {};
  onSelectFocusMember: (userId: string) => void = (_u: string) => {};
  onStopWatchingStream: () => void = () => {};
  onOpenMemberMenu: (userId: string) => void = (_u: string) => {};
  onSendSideChatMessage: (content: string) => void = (_c: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private heroForSlot(isPrimary: boolean): VoiceMemberState | null {
    return isPrimary ? this.heroPrimary : this.heroSecondary;
  }

  @Builder
  private renderParticipantHeroCard(isPrimary: boolean) {
    if (this.heroForSlot(isPrimary) !== null) {
      Column({ space: 12 }) {
        Stack({ alignContent: Alignment.Center }) {
          AvatarCircle({
            displayName: this.heroForSlot(isPrimary)!.nickname.trim().length > 0
              ? this.heroForSlot(isPrimary)!.nickname
              : this.heroForSlot(isPrimary)!.userId,
            sizeVp: 74,
            highlighted: !this.heroForSlot(isPrimary)!.selfMuted &&
              !this.heroForSlot(isPrimary)!.selfDeafened &&
              !this.heroForSlot(isPrimary)!.serverMuted
          })
        }
        .width(84)
        .height(84)
        .borderRadius(999)
        .border({
          width: !this.heroForSlot(isPrimary)!.selfMuted && !this.heroForSlot(isPrimary)!.selfDeafened ? 2.5 : 1,
          color: !this.heroForSlot(isPrimary)!.selfMuted && !this.heroForSlot(isPrimary)!.selfDeafened
            ? OOPZ_FLUORESCENT_GREEN
            : this.palette().border
        })

        Text(
          this.heroForSlot(isPrimary)!.nickname.trim().length > 0
            ? this.heroForSlot(isPrimary)!.nickname
            : this.heroForSlot(isPrimary)!.userId
        )
          .fontSize(16)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })

        if (this.heroForSlot(isPrimary)!.roleBadge.trim().length > 0) {
          Text(this.heroForSlot(isPrimary)!.roleBadge)
            .fontSize(10.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(OOPZ_FLUORESCENT_GREEN)
            .padding({ left: 8, right: 8, top: 2, bottom: 2 })
            .borderRadius(999)
            .backgroundColor(OOPZ_FLUORESCENT_GREEN_SOFT)
        }

        ChannelDualMuteBadges({
          micMuted: this.heroForSlot(isPrimary)!.selfMuted || this.heroForSlot(isPrimary)!.serverMuted,
          deafened: this.heroForSlot(isPrimary)!.selfDeafened,
          iconSizeVp: 14,
          langCode: this.appLangCode
        })
      }
      .layoutWeight(1)
      .constraintSize({ maxWidth: 260, minHeight: 210 })
      .padding(20)
      .justifyContent(FlexAlign.Center)
      .alignItems(HorizontalAlign.Center)
      .borderRadius(22)
      .backgroundColor(cardGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
      .border({
        width: 1.5,
        color: !this.heroForSlot(isPrimary)!.selfMuted && !this.heroForSlot(isPrimary)!.selfDeafened
          ? OOPZ_FLUORESCENT_GREEN
          : effectiveGlassBorder(this.palette(), this.effectMode)
      })
      .accessibilityText(this.heroForSlot(isPrimary)!.nickname)
      .onClick(() => {
        const m: VoiceMemberState | null = this.heroForSlot(isPrimary);
        if (m !== null) {
          this.onOpenMemberMenu(m.userId);
        }
      })
    }
  }

  @Builder
  private renderInvitePartnerHeroCard() {
    Column({ space: 10 }) {
      Stack({ alignContent: Alignment.Center }) {
        SymbolGlyph($r('sys.symbol.person_badge_plus'))
          .fontSize(28)
          .fontColor([OOPZ_FLUORESCENT_GREEN])
          .accessibilityLevel('no')
      }
      .width(68)
      .height(68)
      .borderRadius(999)
      .backgroundColor(OOPZ_FLUORESCENT_GREEN_SOFT)

      Text(ChannelStrings.tr('ch_stage_solo_partner_title', this.appLangCode))
        .fontSize(15)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.palette().text)
        .textAlign(TextAlign.Center)

      Text(ChannelStrings.tr('ch_stage_solo_partner_sub', this.appLangCode))
        .fontSize(11.5)
        .lineHeight(16)
        .fontColor(this.palette().textSub)
        .textAlign(TextAlign.Center)
        .maxLines(2)

      Button(ChannelStrings.tr('ch_stage_send_invite_btn', this.appLangCode))
        .height(32)
        .fontSize(11.5)
        .fontWeight(FontWeight.Bold)
        .fontColor('#FF052E16')
        .backgroundColor(OOPZ_FLUORESCENT_GREEN)
        .borderRadius(999)
        .padding({ left: 14, right: 14 })
        .onClick(() => {
          this.onPostInviteToTextChannel();
        })
    }
    .layoutWeight(1)
    .constraintSize({ maxWidth: 260, minHeight: 210 })
    .padding(20)
    .justifyContent(FlexAlign.Center)
    .alignItems(HorizontalAlign.Center)
    .borderRadius(22)
    .backgroundColor(cardGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
    .border({
      width: 1,
      style: BorderStyle.Dashed,
      color: OOPZ_FLUORESCENT_GREEN
    })
  }

  build() {
    Column() {
      // Stage Top Bar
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

        SymbolGlyph($r('sys.symbol.speaker_wave_3_fill'))
          .fontSize(17)
          .fontColor([OOPZ_FLUORESCENT_GREEN])
          .accessibilityLevel('no')

        Column({ space: 1 }) {
          Row({ space: 6 }) {
            Text(this.channelName)
              .fontSize(15.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .maxLines(1)

            Text(ChannelStrings.tr('ch_tree_live_badge', this.appLangCode))
              .fontSize(9.5)
              .fontWeight(FontWeight.Bold)
              .fontColor('#FFFFFFFF')
              .padding({ left: 6, right: 6, top: 1.5, bottom: 1.5 })
              .borderRadius(4)
              .backgroundColor(OOPZ_LIVE_RED)
          }
          .alignItems(VerticalAlign.Center)

          Text(
            this.hasActiveVideoOrShare
              ? this.stageVideoTitle
              : ChannelStrings.tr('ch_stage_pure_voice_sub', this.appLangCode)
          )
            .fontSize(11)
            .fontColor(this.palette().textSub)
            .maxLines(1)
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)

        Button() {
          SymbolGlyph($r('sys.symbol.message_fill'))
            .fontSize(15)
            .fontColor([this.sideChatVisible ? OOPZ_FLUORESCENT_GREEN : this.palette().textSub])
            .accessibilityLevel('no')
        }
        .width(34)
        .height(34)
        .borderRadius(9)
        .backgroundColor(this.sideChatVisible ? OOPZ_FLUORESCENT_GREEN_SOFT : this.palette().surfaceAlt)
        .accessibilityText(ChannelStrings.tr('ch_stage_side_chat_btn', this.appLangCode))
        .onClick(() => {
          this.onToggleSideChat();
        })

        Stack({ alignContent: Alignment.TopEnd }) {
          Button() {
            SymbolGlyph($r('sys.symbol.gearshape_fill'))
              .fontSize(15)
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
      .border({ width: { bottom: 1 }, color: this.palette().border })
      .alignItems(VerticalAlign.Center)

      // Main Stage Body + Collapsible Voice Side Chat
      Row() {
        Stack({ alignContent: Alignment.Bottom }) {
          Column({ space: 12 }) {
            if (this.hasActiveVideoOrShare && this.roomHandle > 0) {
              // On-demand GPU Video / Screen Share Surface wrapped in ZoomableShareViewportContainer
              Stack({ alignContent: Alignment.TopStart }) {
                ZoomableShareViewportContainer({
                  zoomEnabled: true,
                  stageTag: 'cohavora_channel_voice_video_stage',
                  resetKey: `${this.stageVideoParticipantId}:${this.stageVideoIsScreenShare}`,
                  content: () => {
                    NativeVideoXComponent({
                      roomHandle: this.roomHandle,
                      participantIdentity: this.stageVideoParticipantId,
                      trackSid: this.stageVideoTrackSid,
                      trackSource: this.stageVideoIsScreenShare
                        ? KernelTrackSource.SCREEN_SHARE
                        : KernelTrackSource.CAMERA,
                      isLocalCamera: this.stageVideoIsLocalCamera,
                      mirrorHorizontal: this.stageVideoIsLocalCamera && this.mirrorLocalCamera,
                      surfaceComponentId: 'cohavora_channel_stage_surface'
                    })
                  }
                })

                Row({ space: 8 }) {
                  if (this.stageVideoTitle.length > 0) {
                    Text(this.stageVideoTitle)
                      .fontSize(11.5)
                      .fontWeight(FontWeight.Bold)
                      .fontColor('#FFFFFFFF')
                      .padding({ left: 10, right: 10, top: 4, bottom: 4 })
                      .borderRadius(999)
                      .backgroundColor('#B30F172A')
                  }

                  Blank()

                  Button(ChannelStrings.tr('ch_stage_stop_watching_btn', this.appLangCode))
                    .height(26)
                    .fontSize(11)
                    .fontWeight(FontWeight.Bold)
                    .fontColor('#FFFFFFFF')
                    .backgroundColor('#CC0F172A')
                    .borderRadius(999)
                    .border({ width: 1, color: '#38FFFFFF' })
                    .padding({ left: 10, right: 10 })
                    .onClick(() => {
                      this.onStopWatchingStream();
                    })
                }
                .width('100%')
                .padding(12)
                .alignItems(VerticalAlign.Center)
              }
              .width('100%')
              .layoutWeight(1)
              .borderRadius(18)
              .clip(true)
              .border({ width: 1, color: effectiveGlassBorder(this.palette(), this.effectMode) })
            } else {
              // Pure Voice Mode: Centered Dual Hero Cards — ZERO NativeVideoXComponent GPU Surface mounted!
              Column({ space: 16 }) {
                Row({ space: 16 }) {
                  if (this.heroPrimary !== null) {
                    this.renderParticipantHeroCard(true)
                  }
                  if (this.heroSecondary !== null) {
                    this.renderParticipantHeroCard(false)
                  } else {
                    this.renderInvitePartnerHeroCard()
                  }
                }
                .width('100%')
                .justifyContent(FlexAlign.Center)
                .alignItems(VerticalAlign.Center)
              }
              .width('100%')
              .layoutWeight(1)
              .justifyContent(FlexAlign.Center)
              .alignItems(HorizontalAlign.Center)
            }

            // Member Strip (MVD LazyForEach)
            List({ space: 8 }) {
              LazyForEach(
                this.stageMembersModel,
                (mCard: VoiceStageMemberCardItem) => {
                  ListItem() {
                    VoiceStageMemberCardDelegate({
                      item: mCard,
                      onSelectFocusMember: (uid: string) => {
                        this.onSelectFocusMember(uid);
                      },
                      onOpenMemberMenu: (uid: string) => {
                        this.onOpenMemberMenu(uid);
                      }
                    })
                    .width(208)
                  }
                },
                (mCard: VoiceStageMemberCardItem) => stageMemberCardRenderKey(mCard)
              )
            }
            .listDirection(Axis.Horizontal)
            .width('100%')
            .height(54)
            .scrollBar(BarState.Off)

            // Bottom Navigation Capsules: `< # lastTextChannel` + `▲ All Members (N)` + `Voice Side Chat`
            Row({ space: 10 }) {
              Button(
                this.lastTextChannelName.trim().length > 0
                  ? ChannelStrings.fmt('ch_stage_back_to_text_fmt', this.appLangCode, this.lastTextChannelName)
                  : ChannelStrings.tr('ch_stage_back_to_channels', this.appLangCode)
              )
                .height(34)
                .fontSize(12)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .backgroundColor(this.palette().surfaceAlt)
                .borderRadius(999)
                .border({ width: 1, color: this.palette().border })
                .padding({ left: 14, right: 14 })
                .onClick(() => {
                  this.onBackToLastTextChannel();
                })

              Blank()

              Button(ChannelStrings.fmt('ch_stage_all_members_fmt', this.appLangCode, this.memberCount))
                .height(34)
                .fontSize(12)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.allMembersOpen ? '#FF052E16' : OOPZ_FLUORESCENT_GREEN)
                .backgroundColor(this.allMembersOpen ? OOPZ_FLUORESCENT_GREEN : OOPZ_FLUORESCENT_GREEN_SOFT)
                .borderRadius(999)
                .padding({ left: 14, right: 14 })
                .onClick(() => {
                  this.onToggleAllMembersDrawer(!this.allMembersOpen);
                })
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)
          }
          .width('100%')
          .height('100%')
          .padding(14)

          // `▲ All Members` Drawer Overlay (MVD LazyForEach)
          if (this.allMembersOpen) {
            Column({ space: 10 }) {
              Row() {
                Text(ChannelStrings.fmt('ch_stage_all_members_fmt', this.appLangCode, this.memberCount))
                  .fontSize(14)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().text)
                  .layoutWeight(1)

                Button() {
                  SymbolGlyph($r('sys.symbol.xmark'))
                    .fontSize(14)
                    .fontColor([this.palette().textSub])
                    .accessibilityLevel('no')
                }
                .width(28)
                .height(28)
                .borderRadius(8)
                .backgroundColor(this.palette().surfaceAlt)
                .accessibilityText(AppStrings.get('action_close'))
                .onClick(() => {
                  this.onToggleAllMembersDrawer(false);
                })
              }
              .width('100%')

              List({ space: 8 }) {
                LazyForEach(
                  this.drawerMembersModel,
                  (mCard: VoiceStageMemberCardItem) => {
                    ListItem() {
                      VoiceStageMemberCardDelegate({
                        item: mCard,
                        onSelectFocusMember: (uid: string) => {
                          this.onSelectFocusMember(uid);
                          this.onToggleAllMembersDrawer(false);
                        },
                        onOpenMemberMenu: (uid: string) => {
                          this.onOpenMemberMenu(uid);
                        }
                      })
                    }
                  },
                  (mCard: VoiceStageMemberCardItem) => stageMemberCardRenderKey(mCard)
                )
              }
              .width('100%')
              .constraintSize({ maxHeight: 260 })
              .scrollBar(BarState.Off)
            }
            .width('94%')
            .padding(14)
            .margin({ bottom: 58 })
            .borderRadius(18)
            .backgroundColor(this.palette().surface)
            .border({ width: 1, color: this.palette().border })
          }
        }
        .layoutWeight(1)
        .height('100%')

        // Collapsible Voice-Channel Temporary Text Chat Panel
        if (this.sideChatVisible) {
          Column() {
            Row() {
              Text(ChannelStrings.tr('ch_stage_side_chat_btn', this.appLangCode))
                .fontSize(13.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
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
              .backgroundColor(this.palette().surfaceAlt)
              .accessibilityText(AppStrings.get('action_close'))
              .onClick(() => {
                this.onToggleSideChat();
              })
            }
            .width('100%')
            .padding({ left: 12, right: 10, top: 10, bottom: 8 })
            .border({ width: { bottom: 1 }, color: this.palette().border })

            List({ space: 2 }) {
              LazyForEach(
                this.voiceSideChatModel,
                (msgRow: ChannelMessageRowItem) => {
                  ListItem() {
                    ChannelMessageRowDelegate({
                      item: msgRow,
                      isDmMode: false,
                      onTapSenderAvatar: (uid: string) => {
                        this.onOpenMemberMenu(uid);
                      }
                    })
                  }
                },
                (msgRow: ChannelMessageRowItem) => channelMessageRowRenderKey(msgRow)
              )
            }
            .width('100%')
            .layoutWeight(1)
            .scrollBar(BarState.Off)

            Row({ space: 6 }) {
              TextInput({
                text: this.sideChatDraft,
                placeholder: ChannelStrings.fmt('ch_text_input_placeholder', this.appLangCode, this.channelName)
              })
                .height(36)
                .fontSize(12.5)
                .fontColor(this.palette().text)
                .borderRadius(8)
                .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
                .layoutWeight(1)
                .onChange((val: string) => {
                  this.sideChatDraft = val;
                })
                .onSubmit(() => {
                  const text: string = this.sideChatDraft.trim();
                  if (text.length > 0) {
                    this.sideChatDraft = '';
                    this.onSendSideChatMessage(text);
                  }
                })

              Button() {
                SymbolGlyph($r('sys.symbol.paperplane'))
                  .fontSize(14)
                  .fontColor(['#FF052E16'])
                  .accessibilityLevel('no')
              }
              .width(36)
              .height(36)
              .borderRadius(8)
              .backgroundColor(OOPZ_FLUORESCENT_GREEN)
              .accessibilityText(ChannelStrings.tr('ch_text_send_btn', this.appLangCode))
              .onClick(() => {
                const text: string = this.sideChatDraft.trim();
                if (text.length > 0) {
                  this.sideChatDraft = '';
                  this.onSendSideChatMessage(text);
                }
              })
            }
            .width('100%')
            .padding(10)
          }
          .width(this.isExpandedLayout ? 276 : '100%')
          .height('100%')
          .backgroundColor(cardAltGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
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
