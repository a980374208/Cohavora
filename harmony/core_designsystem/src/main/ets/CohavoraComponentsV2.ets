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
  @Param showDot: boolean = false;
  @Param showSymbol: boolean = false;
  @Param symbolRes: Resource = $r('sys.symbol.lock_fill');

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
    Row({ space: 5 }) {
      if (this.showSymbol) {
        SymbolGlyph(this.symbolRes)
          .fontSize(12)
          .fontColor([this.fgColor(paletteForMode(this.themeMode))])
          .accessibilityLevel('no')
      } else if (this.showDot) {
        Circle({ width: 6, height: 6 })
          .fill(this.fgColor(paletteForMode(this.themeMode)))
          .accessibilityLevel('no')
      }
      Text(this.text)
        .fontSize(12)
        .fontWeight(FontWeight.Medium)
        .fontColor(this.fgColor(paletteForMode(this.themeMode)))
        .maxLines(1)
    }
    .alignItems(VerticalAlign.Center)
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
  @Param fillColor: string = '';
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

  private resolvedDotColor(): string {
    const presenceColor: string = this.presenceDotColor();
    if (presenceColor.length > 0) {
      return presenceColor;
    }
    if (this.highlighted) {
      return paletteForMode(this.themeMode).success;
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
            .backgroundColor(
              this.fillColor.length > 0
                ? this.fillColor
                : paletteForMode(this.themeMode).accent
            )
          Text(this.monogram())
            .fontSize(this.sizeVp * 0.40)
            .fontWeight(FontWeight.Bold)
            .fontColor('#FFFFFFFF')
            .accessibilityLevel('no')
        }
      }
      .width(this.sizeVp)
      .height(this.sizeVp)
      .borderRadius(this.sizeVp * 0.5)

      if (this.resolvedDotColor().length > 0) {
        Circle({
          width: Math.max(10, Math.round(this.sizeVp * 0.27)),
          height: Math.max(10, Math.round(this.sizeVp * 0.27))
        })
          .fill(this.resolvedDotColor())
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
