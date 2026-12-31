// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { ChannelStrings } from './ChannelStrings';
import { OOPZ_LIVE_RED } from './ChannelTypes';

/**
 * Geometric microphone status glyph (zero external resource dependency, safe for @Reusable rows).
 */
@Component
export struct ChannelMicGlyph {
  @Prop muted: boolean = false;
  @Prop colorHex: string = '#FF94A3B8';
  @Prop mutedColorHex: string = OOPZ_LIVE_RED;
  @Prop sizeVp: number = 15;

  private activeColor(): string {
    return this.muted ? this.mutedColorHex : this.colorHex;
  }

  build() {
    Stack({ alignContent: Alignment.Center }) {
      Column({ space: 1 }) {
        Column()
          .width(Math.max(5, Math.round(this.sizeVp * 0.38)))
          .height(Math.max(7, Math.round(this.sizeVp * 0.54)))
          .borderRadius(999)
          .backgroundColor(this.activeColor())
        Column()
          .width(Math.max(8, Math.round(this.sizeVp * 0.58)))
          .height(2)
          .borderRadius(1)
          .backgroundColor(this.activeColor())
      }
      .alignItems(HorizontalAlign.Center)

      if (this.muted) {
        Column()
          .width(this.sizeVp + 2)
          .height(2)
          .borderRadius(1)
          .backgroundColor(this.mutedColorHex)
          .rotate({ angle: -45 })
      }
    }
    .width(this.sizeVp)
    .height(this.sizeVp)
    .accessibilityLevel('no')
  }
}

/**
 * Geometric headphone / earpiece deafen glyph visually distinct from ChannelMicGlyph
 * so simultaneous mic-mute + deafen displays two unmistakable side-by-side icons.
 */
@Component
export struct ChannelHeadsetGlyph {
  @Prop deafened: boolean = false;
  @Prop colorHex: string = '#FF94A3B8';
  @Prop deafenedColorHex: string = OOPZ_LIVE_RED;
  @Prop sizeVp: number = 15;

  private activeColor(): string {
    return this.deafened ? this.deafenedColorHex : this.colorHex;
  }

  build() {
    Stack({ alignContent: Alignment.Center }) {
      Stack({ alignContent: Alignment.Bottom }) {
        Column()
          .width(Math.max(10, Math.round(this.sizeVp * 0.78)))
          .height(Math.max(9, Math.round(this.sizeVp * 0.68)))
          .borderRadius({
            topLeft: 999,
            topRight: 999,
            bottomLeft: 2,
            bottomRight: 2
          })
          .border({
            width: { top: 2, left: 2, right: 2, bottom: 0 },
            color: this.activeColor()
          })

        Row() {
          Column()
            .width(3.5)
            .height(Math.max(5, Math.round(this.sizeVp * 0.36)))
            .borderRadius(1.5)
            .backgroundColor(this.activeColor())
          Blank()
          Column()
            .width(3.5)
            .height(Math.max(5, Math.round(this.sizeVp * 0.36)))
            .borderRadius(1.5)
            .backgroundColor(this.activeColor())
        }
        .width(Math.max(10, Math.round(this.sizeVp * 0.82)))
      }
      .width(this.sizeVp)
      .height(this.sizeVp)

      if (this.deafened) {
        Column()
          .width(this.sizeVp + 2)
          .height(2)
          .borderRadius(1)
          .backgroundColor(this.deafenedColorHex)
          .rotate({ angle: -45 })
      }
    }
    .width(this.sizeVp)
    .height(this.sizeVp)
    .accessibilityLevel('no')
  }
}

/**
 * Enforces the Oopz dual-icon redline: when a member is BOTH mic-muted AND headphone-deafened,
 * BOTH icons are always rendered side-by-side simultaneously.
 */
@Component
export struct ChannelDualMuteBadges {
  @Prop micMuted: boolean = false;
  @Prop deafened: boolean = false;
  @Prop iconSizeVp: number = 14;
  @Prop langCode: string = 'zh';

  build() {
    Row({ space: 4 }) {
      if (this.micMuted) {
        Stack({ alignContent: Alignment.Center }) {
          ChannelMicGlyph({
            muted: true,
            sizeVp: this.iconSizeVp
          })
        }
        .width(this.iconSizeVp + 6)
        .height(this.iconSizeVp + 6)
        .borderRadius(6)
        .backgroundColor('#24EF4444')
        .accessibilityText(ChannelStrings.tr('ch_tree_member_mic_muted', this.langCode))
      }

      if (this.deafened) {
        Stack({ alignContent: Alignment.Center }) {
          ChannelHeadsetGlyph({
            deafened: true,
            sizeVp: this.iconSizeVp
          })
        }
        .width(this.iconSizeVp + 6)
        .height(this.iconSizeVp + 6)
        .borderRadius(6)
        .backgroundColor('#24EF4444')
        .accessibilityText(ChannelStrings.tr('ch_tree_member_deafened', this.langCode))
      }
    }
    .alignItems(VerticalAlign.Center)
  }
}

/**
 * Geometric muted-bell DND glyph.
 */
@Component
export struct ChannelDndBellGlyph {
  @Prop colorHex: string = '#FFF59E0B';
  @Prop sizeVp: number = 13;

  build() {
    Stack({ alignContent: Alignment.Center }) {
      Column({ space: 1 }) {
        Column()
          .width(Math.max(7, Math.round(this.sizeVp * 0.62)))
          .height(Math.max(6, Math.round(this.sizeVp * 0.52)))
          .borderRadius({ topLeft: 999, topRight: 999, bottomLeft: 2, bottomRight: 2 })
          .backgroundColor(this.colorHex)
        Column()
          .width(Math.max(9, Math.round(this.sizeVp * 0.76)))
          .height(1.8)
          .borderRadius(1)
          .backgroundColor(this.colorHex)
      }
      .alignItems(HorizontalAlign.Center)

      Column()
        .width(this.sizeVp + 1)
        .height(1.8)
        .borderRadius(1)
        .backgroundColor(this.colorHex)
        .rotate({ angle: -45 })
    }
    .width(this.sizeVp)
    .height(this.sizeVp)
    .accessibilityLevel('no')
  }
}

/**
 * Geometric phone-down hangup glyph.
 */
@Component
export struct ChannelHangupGlyph {
  @Prop colorHex: string = '#FFFFFFFF';
  @Prop sizeVp: number = 16;

  build() {
    Stack({ alignContent: Alignment.Center }) {
      Column() {
        Row() {
          Column()
            .width(4)
            .height(5)
            .borderRadius(2)
            .backgroundColor(this.colorHex)
          Blank()
          Column()
            .width(4)
            .height(5)
            .borderRadius(2)
            .backgroundColor(this.colorHex)
        }
        .width(this.sizeVp)
      }
      .width(this.sizeVp)
      .height(Math.max(8, Math.round(this.sizeVp * 0.56)))
      .borderRadius({ topLeft: 999, topRight: 999, bottomLeft: 3, bottomRight: 3 })
      .border({
        width: { top: 2.5, left: 0, right: 0, bottom: 0 },
        color: this.colorHex
      })
    }
    .width(this.sizeVp)
    .height(this.sizeVp)
    .accessibilityLevel('no')
  }
}
