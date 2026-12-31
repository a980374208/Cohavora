// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { APP_LANGUAGE_STORAGE_KEY, AppStrings, AppearanceMode } from 'core_model';
import { AvatarCircle, COHAVORA_THEME_MODE_KEY, CohavoraPalette, paletteForMode } from 'core_designsystem';
import { ChannelDndBellGlyph, ChannelDualMuteBadges } from '../ChannelGlyphs';
import { ChannelStrings } from '../ChannelStrings';
import {
  ChannelTreeRowKind,
  FlattenedChannelTreeNode,
  OOPZ_FLUORESCENT_GREEN,
  OOPZ_FLUORESCENT_GREEN_SOFT,
  OOPZ_LIVE_RED,
  createPlaceholderTreeNode,
  formatPad2
} from '../ChannelTypes';

@Reusable
@Component
export struct ChannelTreeRowDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop node: FlattenedChannelTreeNode = createPlaceholderTreeNode();
  onToggleSectionHeader: (kind: ChannelTreeRowKind, sectionChannelId: string) => void =
    (_kind: ChannelTreeRowKind, _sectionChannelId: string) => {};
  onCreateChannelInKind: (kind: string) => void = (_kind: string) => {};
  onSelectTextChannel: (channelId: string) => void = (_channelId: string) => {};
  onToggleVoiceCollapsed: (channelId: string) => void = (_channelId: string) => {};
  onJoinOrOpenVoiceStage: (channelId: string) => void = (_channelId: string) => {};
  onOpenChannelMenu: (channelId: string, isVoice: boolean) => void = (_id: string, _v: boolean) => {};
  onOpenMemberMenu: (userId: string, channelId: string) => void = (_u: string, _c: string) => {};
  onWatchLiveMember: (userId: string, channelId: string) => void = (_u: string, _c: string) => {};

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextNode: Object | undefined | null = params['node'];
    this.node = nextNode !== undefined && nextNode !== null
      ? (nextNode as FlattenedChannelTreeNode)
      : createPlaceholderTreeNode();
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private formatVoiceCapacityText(): string {
    const cap: number = this.node.userLimit > 0 ? this.node.userLimit : 50;
    return `${formatPad2(this.node.memberCount)}/${formatPad2(cap)}`;
  }

  build() {
    if (
      this.node.kind === ChannelTreeRowKind.CATEGORY_HEADER ||
      this.node.kind === ChannelTreeRowKind.TEXT_SECTION_HEADER ||
      this.node.kind === ChannelTreeRowKind.VOICE_SECTION_HEADER
    ) {
      Row({ space: 6 }) {
        Row({ space: 4 }) {
          SymbolGlyph(this.node.collapsed ? $r('sys.symbol.chevron_right') : $r('sys.symbol.chevron_down'))
            .fontSize(11)
            .fontColor([this.palette().textMuted])
            .accessibilityLevel('no')
          Text(this.node.name)
            .fontSize(11.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().textMuted)
            .maxLines(1)
        }
        .layoutWeight(1)
        .padding({ top: 6, bottom: 6 })
        .accessibilityText(this.node.name)
        .onClick(() => {
          this.onToggleSectionHeader(this.node.kind, this.node.channelId);
        })

        if (this.node.canCreateInSection) {
          Button() {
            SymbolGlyph($r('sys.symbol.plus'))
              .fontSize(13)
              .fontColor([this.palette().textSub])
              .accessibilityLevel('no')
          }
          .width(24)
          .height(24)
          .borderRadius(6)
          .backgroundColor('transparent')
          .accessibilityText(
            (this.node.kind === ChannelTreeRowKind.VOICE_SECTION_HEADER ||
              (this.node.kind === ChannelTreeRowKind.CATEGORY_HEADER && this.node.topic === 'voice'))
              ? ChannelStrings.tr('ch_tree_add_voice_channel', this.appLangCode)
              : ChannelStrings.tr('ch_tree_add_text_channel', this.appLangCode)
          )
          .onClick(() => {
            const createVoice: boolean =
              this.node.kind === ChannelTreeRowKind.VOICE_SECTION_HEADER ||
              (this.node.kind === ChannelTreeRowKind.CATEGORY_HEADER && this.node.topic === 'voice');
            this.onCreateChannelInKind(createVoice ? 'voice' : 'text');
          })
        }
      }
      .width('100%')
      .padding({ left: 8, right: 6, top: 8, bottom: 2 })
      .alignItems(VerticalAlign.Center)
    } else if (this.node.kind === ChannelTreeRowKind.TEXT_CHANNEL) {
      Column({ space: 2 }) {
        Row({ space: 6 }) {
          Text('#')
            .fontSize(15)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.node.selected ? OOPZ_FLUORESCENT_GREEN : this.palette().textMuted)

          Text(this.node.name)
            .fontSize(13.5)
            .fontWeight(this.node.selected || this.node.unreadCount > 0 ? FontWeight.Bold : FontWeight.Medium)
            .fontColor(this.node.selected ? this.palette().text : this.palette().textSub)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)

          if (this.node.followed) {
            Text('★')
              .fontSize(11)
              .fontColor('#FFF59E0B')
          }

          if (this.node.dndMuted) {
            ChannelDndBellGlyph({ colorHex: this.palette().textMuted, sizeVp: 12 })
          }

          if (this.node.unreadCount > 0) {
            Text(this.node.unreadCount > 99 ? '99+' : `${this.node.unreadCount}`)
              .fontSize(10)
              .fontWeight(FontWeight.Bold)
              .fontColor('#FFFFFFFF')
              .padding({ left: 5, right: 5, top: 1, bottom: 1 })
              .borderRadius(999)
              .backgroundColor(OOPZ_LIVE_RED)
          }

          Button() {
            Text('⋯')
              .fontSize(13)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().textMuted)
          }
          .width(24)
          .height(22)
          .borderRadius(6)
          .backgroundColor('transparent')
          .accessibilityText(ChannelStrings.tr('ch_tree_channel_more', this.appLangCode))
          .onClick(() => {
            this.onOpenChannelMenu(this.node.channelId, false);
          })
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        Text(
          this.node.lastMsgPreview.trim().length > 0
            ? this.node.lastMsgPreview
            : (this.node.topic.trim().length > 0
              ? this.node.topic
              : ChannelStrings.tr('ch_tree_no_preview', this.appLangCode))
        )
          .fontSize(11)
          .fontColor(this.palette().textMuted)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
          .padding({ left: 16 })
          .width('100%')
      }
      .width('100%')
      .padding({ left: 10, right: 6, top: 7, bottom: 7 })
      .borderRadius(10)
      .backgroundColor(this.node.selected ? OOPZ_FLUORESCENT_GREEN_SOFT : 'transparent')
      .border({
        width: this.node.selected ? 1 : 0,
        color: this.node.selected ? OOPZ_FLUORESCENT_GREEN : 'transparent'
      })
      .accessibilityText(`# ${this.node.name}`)
      .onClick(() => {
        this.onSelectTextChannel(this.node.channelId);
      })
    } else if (this.node.kind === ChannelTreeRowKind.VOICE_CHANNEL) {
      Row({ space: 5 }) {
        Row({ space: 5 }) {
          SymbolGlyph($r('sys.symbol.speaker_wave_2_fill'))
            .fontSize(14)
            .fontColor([
              this.node.connectedHere ? OOPZ_FLUORESCENT_GREEN : this.palette().textSub
            ])
            .accessibilityLevel('no')

          SymbolGlyph(this.node.collapsed ? $r('sys.symbol.chevron_right') : $r('sys.symbol.chevron_down'))
            .fontSize(10.5)
            .fontColor([this.palette().textMuted])
            .accessibilityLevel('no')

          Text(this.node.name)
            .fontSize(13.5)
            .fontWeight(this.node.connectedHere ? FontWeight.Bold : FontWeight.Medium)
            .fontColor(this.node.connectedHere ? OOPZ_FLUORESCENT_GREEN : this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)

          if (this.node.liveActive) {
            Text(ChannelStrings.tr('ch_tree_live_badge', this.appLangCode))
              .fontSize(9)
              .fontWeight(FontWeight.Bold)
              .fontColor('#FFFFFFFF')
              .padding({ left: 5, right: 5, top: 1.5, bottom: 1.5 })
              .borderRadius(4)
              .backgroundColor(OOPZ_LIVE_RED)
          }

          Text(this.formatVoiceCapacityText())
            .fontSize(10.5)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().textMuted)
            .padding({ left: 5, right: 5, top: 1.5, bottom: 1.5 })
            .borderRadius(6)
            .backgroundColor(this.palette().surfaceAlt)
        }
        .layoutWeight(1)
        .alignItems(VerticalAlign.Center)
        .accessibilityText(this.node.name)
        .gesture(
          GestureGroup(
            GestureMode.Exclusive,
            TapGesture({ count: 2 })
              .onAction(() => {
                this.onJoinOrOpenVoiceStage(this.node.channelId);
              }),
            TapGesture({ count: 1 })
              .onAction(() => {
                this.onToggleVoiceCollapsed(this.node.channelId);
              })
          )
        )

        Button(
          this.node.connectedHere
            ? ChannelStrings.tr('ch_tree_open_stage_pill', this.appLangCode)
            : ChannelStrings.tr('ch_tree_join_voice_pill', this.appLangCode)
        )
          .height(22)
          .fontSize(10)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.node.connectedHere ? '#FF052E16' : OOPZ_FLUORESCENT_GREEN)
          .backgroundColor(this.node.connectedHere ? OOPZ_FLUORESCENT_GREEN : OOPZ_FLUORESCENT_GREEN_SOFT)
          .borderRadius(999)
          .padding({ left: 7, right: 7 })
          .onClick(() => {
            this.onJoinOrOpenVoiceStage(this.node.channelId);
          })

        Button() {
          Text('⋯')
            .fontSize(13)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().textMuted)
        }
        .width(22)
        .height(22)
        .borderRadius(6)
        .backgroundColor('transparent')
        .accessibilityText(ChannelStrings.tr('ch_tree_channel_more', this.appLangCode))
        .onClick(() => {
          this.onOpenChannelMenu(this.node.channelId, true);
        })
      }
      .width('100%')
      .padding({ left: 10, right: 4, top: 7, bottom: 7 })
      .borderRadius(10)
      .backgroundColor(this.node.connectedHere ? OOPZ_FLUORESCENT_GREEN_SOFT : 'transparent')
      .alignItems(VerticalAlign.Center)
    } else {
      // Nested VOICE_MEMBER row under expanded voice channel
      Row({ space: 8 }) {
        Stack({ alignContent: Alignment.Center }) {
          AvatarCircle({
            displayName: this.node.memberNickname,
            sizeVp: 24,
            highlighted: this.node.memberSpeaking
          })
        }
        .width(28)
        .height(28)
        .borderRadius(999)
        .border({
          width: this.node.memberSpeaking ? 2 : 0,
          color: this.node.memberSpeaking ? OOPZ_FLUORESCENT_GREEN : 'transparent'
        })

        Text(this.node.memberNickname)
          .fontSize(12.5)
          .fontWeight(this.node.memberSpeaking ? FontWeight.Bold : FontWeight.Normal)
          .fontColor(this.node.memberSpeaking ? OOPZ_FLUORESCENT_GREEN : this.palette().textSub)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
          .layoutWeight(1)

        if (this.node.memberScreenSharing) {
          Text(ChannelStrings.tr('ch_tree_streaming_badge', this.appLangCode))
            .fontSize(9)
            .fontWeight(FontWeight.Bold)
            .fontColor('#FFFFFFFF')
            .padding({ left: 5, right: 5, top: 1, bottom: 1 })
            .borderRadius(4)
            .backgroundColor(OOPZ_LIVE_RED)
        }

        ChannelDualMuteBadges({
          micMuted: this.node.memberSelfMuted || this.node.memberServerMuted,
          deafened: this.node.memberSelfDeafened,
          iconSizeVp: 12,
          langCode: this.appLangCode
        })
      }
      .width('100%')
      .padding({ left: 28, right: 8, top: 4, bottom: 4 })
      .borderRadius(8)
      .alignItems(VerticalAlign.Center)
      .accessibilityText(this.node.memberNickname)
      .onClick(() => {
        if (this.node.memberScreenSharing) {
          this.onWatchLiveMember(this.node.memberUserId, this.node.channelId);
        } else {
          this.onOpenMemberMenu(this.node.memberUserId, this.node.channelId);
        }
      })
    }
  }
}
