// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  APP_LANGUAGE_STORAGE_KEY,
  AppStrings,
  AppearanceMode,
  MessageReaction,
  resolveChannelMediaUrl
} from 'core_model';
import {
  AvatarCircle,
  COHAVORA_EFFECT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  CohavoraPalette,
  cardGlass,
  effectiveGlassBorder,
  paletteForMode
} from 'core_designsystem';
import { ChannelStrings } from '../ChannelStrings';
import {
  ChannelMessageRowItem,
  ChannelMessageRowKind,
  OOPZ_FLUORESCENT_GREEN,
  OOPZ_FLUORESCENT_GREEN_SOFT,
  createPlaceholderMessageRow,
  isReactionActiveForUser
} from '../ChannelTypes';

@Reusable
@Component
export struct ChannelMessageRowDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'nebula';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop item: ChannelMessageRowItem = createPlaceholderMessageRow();
  @Prop isDmMode: boolean = false;
  @State private showQuickEmojis: boolean = false;

  onReplyMessage: (messageId: string, senderName: string, preview: string) => void =
    (_id: string, _s: string, _p: string) => {};
  onToggleReaction: (messageId: string, emoji: string, currentlyMe: boolean) => void =
    (_id: string, _e: string, _me: boolean) => {};
  onTogglePin: (messageId: string, nextPinned: boolean) => void = (_id: string, _p: boolean) => {};
  onDeleteMessage: (messageId: string) => void = (_id: string) => {};
  onJoinInviteVoice: (guildId: string, channelId: string) => void = (_g: string, _c: string) => {};
  onTapSenderAvatar: (userId: string) => void = (_u: string) => {};

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextItem: Object | undefined | null = params['item'];
    this.item = nextItem !== undefined && nextItem !== null
      ? (nextItem as ChannelMessageRowItem)
      : createPlaceholderMessageRow();
    const nextDm: Object | undefined | null = params['isDmMode'];
    this.isDmMode = typeof nextDm === 'boolean' ? nextDm : false;
    this.showQuickEmojis = false;
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private isReactionByMe(r: MessageReaction): boolean {
    return isReactionActiveForUser(r, this.item.viewerUserId);
  }

  private stickerEmoji(rawKey: string): string {
    const key: string = rawKey.trim().toLowerCase();
    if (key === 'fist_pump') {
      return '✊';
    }
    if (key === 'laugh_slap') {
      return '🤣';
    }
    if (key === 'fire_hype') {
      return '🔥';
    }
    if (key === 'heart_pulse') {
      return '💖';
    }
    if (key === 'party_cheers') {
      return '🎉';
    }
    if (key === 'peek_eyes') {
      return '👀';
    }
    if (key === 'trophy_gg') {
      return '🏆';
    }
    if (key === 'sleep_fish') {
      return '🐟';
    }
    return '✨';
  }

  private stickerAccentHex(rawKey: string): string {
    const key: string = rawKey.trim().toLowerCase();
    if (key === 'fist_pump') {
      return '#FFF59E0B';
    }
    if (key === 'laugh_slap') {
      return '#FFFBBF24';
    }
    if (key === 'fire_hype') {
      return '#FFEF4444';
    }
    if (key === 'heart_pulse') {
      return '#FFEC4899';
    }
    if (key === 'party_cheers') {
      return '#FF8B5CF6';
    }
    if (key === 'peek_eyes') {
      return '#FF38BDF8';
    }
    if (key === 'trophy_gg') {
      return '#FF22C55E';
    }
    if (key === 'sleep_fish') {
      return '#FF14B8A6';
    }
    return this.palette().accent;
  }

  private stickerSurfaceHex(rawKey: string): string {
    const key: string = rawKey.trim().toLowerCase();
    if (key === 'fist_pump' || key === 'laugh_slap') {
      return '#22F59E0B';
    }
    if (key === 'fire_hype') {
      return '#22EF4444';
    }
    if (key === 'heart_pulse') {
      return '#22EC4899';
    }
    if (key === 'party_cheers') {
      return '#228B5CF6';
    }
    if (key === 'peek_eyes') {
      return '#2238BDF8';
    }
    if (key === 'trophy_gg') {
      return '#2222C55E';
    }
    if (key === 'sleep_fish') {
      return '#2214B8A6';
    }
    return this.palette().accentSoft;
  }

  private resolvedImageUrl(): string {
    const direct: string = resolveChannelMediaUrl(this.item.imageUrl);
    if (direct.length > 0) {
      return direct;
    }
    return resolveChannelMediaUrl(this.item.content);
  }

  private resolvedImageWidthVp(): number {
    if (this.item.imageWidth > 0 && this.item.imageHeight > 0) {
      const ratio: number = this.item.imageWidth / this.item.imageHeight;
      if (ratio >= 1.2) {
        return 224;
      }
      if (ratio <= 0.8) {
        return 152;
      }
      return 192;
    }
    return 210;
  }

  private resolvedImageHeightVp(): number {
    const w: number = this.resolvedImageWidthVp();
    if (this.item.imageWidth > 0 && this.item.imageHeight > 0) {
      const rawH: number = Math.round(w * (this.item.imageHeight / this.item.imageWidth));
      return Math.max(108, Math.min(220, rawH));
    }
    return 140;
  }

  @Builder
  private renderReactionChipAt(idx: number) {
    if (idx < this.item.reactions.length) {
      Row({ space: 4 }) {
        Text(this.item.reactions[idx].emoji)
          .fontSize(12)
        Text(`${this.item.reactions[idx].count}`)
          .fontSize(11)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.isReactionByMe(this.item.reactions[idx]) ? OOPZ_FLUORESCENT_GREEN : this.palette().textSub)
      }
      .padding({ left: 7, right: 7, top: 3, bottom: 3 })
      .margin({ right: 6, top: 4 })
      .borderRadius(999)
      .backgroundColor(this.isReactionByMe(this.item.reactions[idx]) ? OOPZ_FLUORESCENT_GREEN_SOFT : this.palette().surfaceAlt)
      .border({
        width: 1,
        color: this.isReactionByMe(this.item.reactions[idx]) ? OOPZ_FLUORESCENT_GREEN : this.palette().border
      })
      .accessibilityText(`${this.item.reactions[idx].emoji} ${this.item.reactions[idx].count}`)
      .onClick(() => {
        if (!this.isDmMode && idx < this.item.reactions.length) {
          this.onToggleReaction(
            this.item.messageId,
            this.item.reactions[idx].emoji,
            this.isReactionByMe(this.item.reactions[idx])
          );
        }
      })
    }
  }

  @Builder
  private renderQuickEmojiBtn(emoji: string) {
    Button(emoji)
      .height(28)
      .fontSize(13)
      .backgroundColor(this.palette().surfaceAlt)
      .borderRadius(8)
      .padding({ left: 7, right: 7 })
      .onClick(() => {
        this.showQuickEmojis = false;
        let hasMe: boolean = false;
        for (let i: number = 0; i < this.item.reactions.length; i++) {
          if (
            this.item.reactions[i].emoji === emoji &&
            this.isReactionByMe(this.item.reactions[i])
          ) {
            hasMe = true;
            break;
          }
        }
        this.onToggleReaction(this.item.messageId, emoji, hasMe);
      })
  }

  build() {
    if (this.item.rowKind === ChannelMessageRowKind.DATE_DIVIDER) {
      Row({ space: 10 }) {
        Divider().color(this.palette().border).layoutWeight(1)
        Text(this.item.dateLabel)
          .fontSize(11)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().textMuted)
        Divider().color(this.palette().border).layoutWeight(1)
      }
      .width('100%')
      .padding({ top: 10, bottom: 6, left: 12, right: 12 })
      .alignItems(VerticalAlign.Center)
    } else {
      Row({ space: 10 }) {
        Column() {
          AvatarCircle({
            displayName: this.item.senderNickname,
            imageUrl: resolveChannelMediaUrl(this.item.senderAvatarUrl),
            sizeVp: 36,
            highlighted: this.item.isOwnMessage
          })
        }
        .accessibilityText(this.item.senderNickname)
        .onClick(() => {
          this.onTapSenderAvatar(this.item.senderUserId);
        })

        Column({ space: 4 }) {
          Row({ space: 6 }) {
            Text(this.item.senderNickname)
              .fontSize(13.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(
                this.item.senderRoleColor.trim().length > 0
                  ? this.item.senderRoleColor
                  : this.palette().text
              )
              .maxLines(1)

            Text(this.item.timeText)
              .fontSize(10.5)
              .fontColor(this.palette().textMuted)

            if (this.item.pinned) {
              Text(ChannelStrings.tr('ch_msg_pinned_badge', this.appLangCode))
                .fontSize(9.5)
                .fontWeight(FontWeight.Bold)
                .fontColor('#FFF59E0B')
                .padding({ left: 5, right: 5, top: 1, bottom: 1 })
                .borderRadius(4)
                .backgroundColor('#26F59E0B')
            }
          }
          .width('100%')
          .alignItems(VerticalAlign.Center)

          if (this.item.replyToId.length > 0 && !this.item.deleted) {
            Row({ space: 6 }) {
              Column()
                .width(2.5)
                .height(16)
                .borderRadius(2)
                .backgroundColor(OOPZ_FLUORESCENT_GREEN)
              Text(
                this.item.replySenderName.length > 0
                  ? `@${this.item.replySenderName}: ${this.item.replyPreview}`
                  : this.item.replyPreview
              )
                .fontSize(11.5)
                .fontColor(this.palette().textSub)
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })
                .layoutWeight(1)
            }
            .width('100%')
            .padding({ left: 6, right: 8, top: 4, bottom: 4 })
            .borderRadius(6)
            .backgroundColor(this.palette().surfaceAlt)
          }

          if (this.item.deleted) {
            Text(ChannelStrings.tr('ch_msg_deleted_placeholder', this.appLangCode))
              .fontSize(12.5)
              .fontStyle(FontStyle.Italic)
              .fontColor(this.palette().textMuted)
              .width('100%')
          } else {
            if (this.item.msgKind === 'sticker') {
              Column({ space: 5 }) {
                Text(this.stickerEmoji(this.item.content))
                  .fontSize(38)
                  .lineHeight(44)
                Text(ChannelStrings.stickerLabel(this.item.content, this.appLangCode))
                  .fontSize(11.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.stickerAccentHex(this.item.content))
                  .maxLines(1)
              }
              .padding({ left: 18, right: 18, top: 12, bottom: 10 })
              .margin({ top: 2 })
              .borderRadius(16)
              .backgroundColor(this.stickerSurfaceHex(this.item.content))
              .border({ width: 1, color: this.stickerAccentHex(this.item.content) })
              .alignItems(HorizontalAlign.Center)
            } else if (this.item.msgKind === 'image') {
              Column({ space: 4 }) {
                Stack({ alignContent: Alignment.BottomEnd }) {
                  if (this.resolvedImageUrl().length > 0) {
                    Image(this.resolvedImageUrl())
                      .width(this.resolvedImageWidthVp())
                      .height(this.resolvedImageHeightVp())
                      .objectFit(ImageFit.Cover)
                      .autoResize(true)
                      .borderRadius(14)
                      .accessibilityLevel('no')
                  } else {
                    Column()
                      .width(this.resolvedImageWidthVp())
                      .height(this.resolvedImageHeightVp())
                      .borderRadius(14)
                      .backgroundColor(this.palette().surfaceAlt)
                  }

                  if (this.item.imageWidth > 0 && this.item.imageHeight > 0) {
                    Text(`${this.item.imageWidth}×${this.item.imageHeight}`)
                      .fontSize(9.5)
                      .fontWeight(FontWeight.Medium)
                      .fontColor('#FFFFFFFF')
                      .padding({ left: 5, right: 5, top: 1.5, bottom: 1.5 })
                      .margin(6)
                      .borderRadius(6)
                      .backgroundColor('#990F172A')
                  }
                }
                .width(this.resolvedImageWidthVp())
                .height(this.resolvedImageHeightVp())
                .borderRadius(14)
                .clip(true)
                .backgroundColor(this.palette().surfaceAlt)
                .border({ width: 1, color: this.palette().border })

                if (
                  this.item.content.trim().length > 0 &&
                  this.item.content.trim() !== this.item.imageUrl.trim() &&
                  resolveChannelMediaUrl(this.item.content) !== this.resolvedImageUrl()
                ) {
                  Text(this.item.content)
                    .fontSize(13)
                    .lineHeight(19)
                    .fontColor(this.palette().text)
                    .width('100%')
                }
              }
              .alignItems(HorizontalAlign.Start)
            } else if (this.item.content.trim().length > 0) {
              Text(this.item.content)
                .fontSize(13.5)
                .lineHeight(20)
                .fontColor(this.palette().text)
                .width('100%')
            }

            if (this.item.inviteChannelId.trim().length > 0) {
              Row({ space: 10 }) {
                Stack({ alignContent: Alignment.Center }) {
                  SymbolGlyph($r('sys.symbol.speaker_wave_3_fill'))
                    .fontSize(18)
                    .fontColor([OOPZ_FLUORESCENT_GREEN])
                    .accessibilityLevel('no')
                }
                .width(38)
                .height(38)
                .borderRadius(10)
                .backgroundColor(OOPZ_FLUORESCENT_GREEN_SOFT)

                Column({ space: 2 }) {
                  Text(ChannelStrings.tr('ch_msg_voice_invite_title', this.appLangCode))
                    .fontSize(11)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(OOPZ_FLUORESCENT_GREEN)
                  Text(
                    this.item.inviteChannelName.trim().length > 0
                      ? this.item.inviteChannelName
                      : this.item.inviteChannelId
                  )
                    .fontSize(14)
                    .fontWeight(FontWeight.Bold)
                    .fontColor(this.palette().text)
                    .maxLines(1)
                }
                .layoutWeight(1)
                .alignItems(HorizontalAlign.Start)

                Button(
                  ChannelStrings.tr(
                    this.item.isConnectedInviteChannel ? 'ch_msg_voice_invite_joined' : 'ch_msg_voice_invite_join',
                    this.appLangCode
                  )
                )
                  .height(32)
                  .fontSize(12)
                  .fontWeight(FontWeight.Bold)
                  .fontColor('#FF052E16')
                  .backgroundColor(OOPZ_FLUORESCENT_GREEN)
                  .borderRadius(999)
                  .padding({ left: 12, right: 12 })
                  .onClick(() => {
                    this.onJoinInviteVoice(this.item.inviteGuildId, this.item.inviteChannelId);
                  })
              }
              .width('100%')
              .padding(10)
              .margin({ top: 4 })
              .borderRadius(12)
              .backgroundColor(cardGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
              .border({ width: 1, color: OOPZ_FLUORESCENT_GREEN })
              .alignItems(VerticalAlign.Center)
            }

            if (this.item.reactions.length > 0) {
              Flex({ wrap: FlexWrap.Wrap, justifyContent: FlexAlign.Start }) {
                this.renderReactionChipAt(0)
                this.renderReactionChipAt(1)
                this.renderReactionChipAt(2)
                this.renderReactionChipAt(3)
                this.renderReactionChipAt(4)
                this.renderReactionChipAt(5)
              }
              .width('100%')
            }

            if (this.showQuickEmojis && !this.isDmMode) {
              Row({ space: 6 }) {
                this.renderQuickEmojiBtn('👍')
                this.renderQuickEmojiBtn('🔥')
                this.renderQuickEmojiBtn('🎉')
                this.renderQuickEmojiBtn('❤️')
                this.renderQuickEmojiBtn('😂')
                this.renderQuickEmojiBtn('🚀')
              }
              .padding({ top: 4 })
            }

            Row({ space: 8 }) {
              Text(ChannelStrings.tr('ch_msg_action_reply', this.appLangCode))
                .fontSize(11)
                .fontColor(this.palette().textMuted)
                .padding({ top: 2, bottom: 2, right: 4 })
                .accessibilityText(ChannelStrings.tr('ch_msg_action_reply', this.appLangCode))
                .onClick(() => {
                  this.onReplyMessage(this.item.messageId, this.item.senderNickname, this.item.content);
                })

              if (!this.isDmMode) {
                Text(ChannelStrings.tr('ch_msg_action_react', this.appLangCode))
                  .fontSize(11)
                  .fontColor(this.palette().textMuted)
                  .padding({ top: 2, bottom: 2, right: 4 })
                  .accessibilityText(ChannelStrings.tr('ch_msg_action_react', this.appLangCode))
                  .onClick(() => {
                    this.showQuickEmojis = !this.showQuickEmojis;
                  })

                if (this.item.canManageMessage) {
                  Text(
                    ChannelStrings.tr(
                      this.item.pinned ? 'ch_msg_action_unpin' : 'ch_msg_action_pin',
                      this.appLangCode
                    )
                  )
                    .fontSize(11)
                    .fontColor(this.palette().textMuted)
                    .padding({ top: 2, bottom: 2, right: 4 })
                    .onClick(() => {
                      this.onTogglePin(this.item.messageId, !this.item.pinned);
                    })

                  Text(ChannelStrings.tr('ch_msg_action_delete', this.appLangCode))
                    .fontSize(11)
                    .fontColor(this.palette().danger)
                    .padding({ top: 2, bottom: 2 })
                    .onClick(() => {
                      this.onDeleteMessage(this.item.messageId);
                    })
                }
              }
            }
            .padding({ top: 2 })
          }
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)
      }
      .width('100%')
      .padding({ left: 12, right: 12, top: 8, bottom: 8 })
      .borderRadius(12)
      .backgroundColor(
        this.item.pinned
          ? cardGlass(this.palette(), this.effectMode, this.panelOpacityDelta)
          : 'transparent'
      )
      .border({
        width: this.item.pinned ? 1 : 0,
        color: this.item.pinned ? effectiveGlassBorder(this.palette(), this.effectMode) : 'transparent'
      })
      .alignItems(VerticalAlign.Top)
    }
  }
}
