// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppearanceMode, AppStrings, UserPresenceStatus } from 'core_model';
import {
  CohavoraPalette,
  paletteForMode
} from './CohavoraTheme';
import { StatusBadgeTone } from './CohavoraComponents';

/**
 * ArkUI State Management V2 (@ComponentV2) design primitives safe inside @ReusableV2 & Repeat trees.
 */
@ComponentV2
export struct StatusBadgePillV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param text: string = '';
  @Param tone: StatusBadgeTone = StatusBadgeTone.NEUTRAL;
  @Param pillTag: string = '';
  @Param accessibilityLabel: string = '';

  private bgColor(p: CohavoraPalette): string {
    switch (this.tone) {
      case StatusBadgeTone.ACCENT:
        return p.accentSoft;
      case StatusBadgeTone.SUCCESS:
        return p.successSoft;
      case StatusBadgeTone.WARNING:
        return p.warningSoft;
      case StatusBadgeTone.DANGER:
        return p.dangerSoft;
      default:
        return p.surfaceAlt;
    }
  }

  private fgColor(p: CohavoraPalette): string {
    switch (this.tone) {
      case StatusBadgeTone.ACCENT:
        return p.accent;
      case StatusBadgeTone.SUCCESS:
        return p.success;
      case StatusBadgeTone.WARNING:
        return p.warning;
      case StatusBadgeTone.DANGER:
        return p.danger;
      default:
        return p.textSub;
    }
  }

  build() {
    Row({ space: 6 }) {
      Circle({ width: 6, height: 6 })
        .fill(this.fgColor(paletteForMode(this.themeMode)))
        .accessibilityLevel('no')
      Text(this.text)
        .fontSize(12)
        .fontWeight(FontWeight.Medium)
        .fontColor(this.fgColor(paletteForMode(this.themeMode)))
        .maxLines(1)
    }
    .id(this.pillTag.length > 0 ? this.pillTag : undefined)
    .padding({ left: 10, right: 10, top: 5, bottom: 5 })
    .borderRadius(999)
    .backgroundColor(this.bgColor(paletteForMode(this.themeMode)))
    .accessibilityText(this.accessibilityLabel.length > 0 ? this.accessibilityLabel : this.text)
    .renderGroup(true)
  }
}

@ComponentV2
export struct AvatarCircleV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param displayName: string = '';
  @Param imageUrl: string = '';
  @Param sizeVp: number = 42;
  @Param highlighted: boolean = false;
  @Param presenceStatus: UserPresenceStatus | string = '';
  @Param accessibilityLabel: string = '';

  private resolvedAccessibilityText(): string {
    if (this.accessibilityLabel.length > 0) {
      return this.accessibilityLabel;
    }
    const trimmed: string = this.displayName.trim();
    if (trimmed.length > 0) {
      return trimmed;
    }
    return AppStrings.get('a11y_avatar_badge');
  }

  private monogram(): string {
    const trimmed: string = this.displayName.trim();
    if (trimmed.length === 0) {
      return '?';
    }
    return trimmed.substring(0, 1).toUpperCase();
  }

  private presenceDotColor(): string {
    const statusStr: string = String(this.presenceStatus);
    if (statusStr === UserPresenceStatus.ONLINE) {
      return paletteForMode(this.themeMode).success;
    }
    if (statusStr === UserPresenceStatus.IN_MEETING) {
      return paletteForMode(this.themeMode).accent;
    }
    if (statusStr === UserPresenceStatus.BUSY) {
      return paletteForMode(this.themeMode).warning;
    }
    if (statusStr === UserPresenceStatus.OFFLINE) {
      return '#FF64748B';
    }
    return '';
  }

  build() {
    Stack({ alignContent: Alignment.BottomEnd }) {
      Stack({ alignContent: Alignment.Center }) {
        if (this.imageUrl.trim().length > 0) {
          Image(this.imageUrl)
            .width(this.sizeVp)
            .height(this.sizeVp)
            .borderRadius(this.sizeVp * 0.5)
            .objectFit(ImageFit.Cover)
            .autoResize(true)
            .accessibilityLevel('no')
        } else {
          Column()
            .width(this.sizeVp)
            .height(this.sizeVp)
            .borderRadius(this.sizeVp * 0.5)
            .backgroundColor(paletteForMode(this.themeMode).accentSoft)
          Text(this.monogram())
            .fontSize(this.sizeVp * 0.42)
            .fontWeight(600)
            .fontColor(paletteForMode(this.themeMode).accent)
            .accessibilityLevel('no')
        }
      }
      .width(this.sizeVp)
      .height(this.sizeVp)
      .borderRadius(this.sizeVp * 0.5)
      .border({
        width: this.highlighted ? 2 : 0,
        color: paletteForMode(this.themeMode).success
      })

      if (this.presenceDotColor().length > 0) {
        Circle({ width: Math.max(8, this.sizeVp * 0.25), height: Math.max(8, this.sizeVp * 0.25) })
          .fill(this.presenceDotColor())
          .stroke(paletteForMode(this.themeMode).surface)
          .strokeWidth(1.5)
          .accessibilityLevel('no')
      }
    }
    .width(this.sizeVp)
    .height(this.sizeVp)
    .accessibilityText(this.resolvedAccessibilityText())
  }
}
