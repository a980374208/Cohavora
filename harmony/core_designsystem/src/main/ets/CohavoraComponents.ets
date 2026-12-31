// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppearanceMode, AppStrings, UserPresenceStatus } from 'core_model';
import {
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_EFFECT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  CohavoraPalette,
  cardGlass,
  effectiveGlassBorder,
  navGlassBg,
  scheduleGlass,
  paletteForMode
} from './CohavoraTheme';
import { CohavoraTestTags } from './CohavoraTestTags';
import { EffectBackground, EffectInput, EffectScene } from './EffectBackground';

@Builder
function emptyCardSlot(): void {}

export enum StatusBadgeTone {
  NEUTRAL = 'neutral',
  ACCENT = 'accent',
  SUCCESS = 'success',
  WARNING = 'warning',
  DANGER = 'danger'
}

export interface NavBarTabItem {
  id: string;
  label: string;
  testTag: string;
  badgeCount?: number;
}

@Component
export struct CohavoraLogoMark {
  @Prop @Watch('onLogoSizeChanged') sizeVp: number = 40;
  @Prop accessibilityLabel: string = '';

  private readonly logoSettings: RenderingContextSettings = new RenderingContextSettings(true);
  private readonly logoCtx: CanvasRenderingContext2D = new CanvasRenderingContext2D(this.logoSettings);
  private logoReady: boolean = false;

  private onLogoSizeChanged(): void {
    if (this.logoReady) {
      this.drawLogo();
    }
  }

  private drawLogo(): void {
    const ctx: CanvasRenderingContext2D = this.logoCtx;
    const w: number = ctx.width > 0 ? ctx.width : this.sizeVp;
    const h: number = ctx.height > 0 ? ctx.height : this.sizeVp;
    if (w <= 0 || h <= 0) {
      return;
    }
    ctx.clearRect(0, 0, w, h);
    ctx.save();
    ctx.scale(w / 256.0, h / 256.0);
    ctx.translate(25.0, 0.0);

    // Top arc (#137A77)
    ctx.fillStyle = '#137A77';
    ctx.beginPath();
    ctx.moveTo(190, 32);
    ctx.lineTo(120, 32);
    ctx.bezierCurveTo(78, 32, 47, 50, 26, 82);
    ctx.quadraticCurveTo(23, 87, 28, 90);
    ctx.lineTo(56, 108);
    ctx.quadraticCurveTo(61, 111, 65, 105);
    ctx.bezierCurveTo(78, 84, 96, 74, 121, 74);
    ctx.lineTo(190, 74);
    ctx.quadraticCurveTo(198, 74, 198, 66);
    ctx.lineTo(198, 40);
    ctx.quadraticCurveTo(198, 32, 190, 32);
    ctx.closePath();
    ctx.fill();

    // Middle blade (#29A69B)
    ctx.fillStyle = '#29A69B';
    ctx.beginPath();
    ctx.moveTo(15, 109);
    ctx.quadraticCurveTo(11, 107, 9, 112);
    ctx.bezierCurveTo(6, 123, 6, 133, 9, 144);
    ctx.quadraticCurveTo(11, 149, 15, 147);
    ctx.lineTo(47, 135);
    ctx.quadraticCurveTo(55, 132, 55, 128);
    ctx.quadraticCurveTo(55, 124, 47, 121);
    ctx.closePath();
    ctx.fill();

    // Bottom arc (#137A77)
    ctx.fillStyle = '#137A77';
    ctx.beginPath();
    ctx.moveTo(190, 224);
    ctx.lineTo(120, 224);
    ctx.bezierCurveTo(78, 224, 47, 206, 26, 174);
    ctx.quadraticCurveTo(23, 169, 28, 166);
    ctx.lineTo(56, 148);
    ctx.quadraticCurveTo(61, 145, 65, 151);
    ctx.bezierCurveTo(78, 172, 96, 182, 121, 182);
    ctx.lineTo(190, 182);
    ctx.quadraticCurveTo(198, 182, 198, 190);
    ctx.lineTo(198, 216);
    ctx.quadraticCurveTo(198, 224, 190, 224);
    ctx.closePath();
    ctx.fill();

    ctx.restore();
  }

  build() {
    Canvas(this.logoCtx)
      .width(this.sizeVp)
      .height(this.sizeVp)
      .onReady(() => {
        this.logoReady = true;
        this.drawLogo();
      })
      .onAreaChange((_oldArea: Area, _newArea: Area) => {
        if (this.logoReady) {
          this.drawLogo();
        }
      })
      .accessibilityLevel(this.accessibilityLabel.length > 0 ? 'auto' : 'no')
      .accessibilityText(this.accessibilityLabel)
  }
}

@Component
export struct CohavoraCard {
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'off';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @Prop glass: boolean = true;
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @BuilderParam content: () => void = emptyCardSlot;
  @Prop cardPadding: number = 16;
  @Prop cardRadius: number = 18;
  @Prop cardTag: string = '';

  build() {
    Column() {
      this.content()
    }
    .id(this.cardTag.length > 0 ? this.cardTag : undefined)
    .width('100%')
    .padding(this.cardPadding)
    .borderRadius(this.cardRadius)
    .backgroundColor(
      this.glass
        ? cardGlass(paletteForMode(this.themeMode), this.effectMode, this.panelOpacityDelta)
        : paletteForMode(this.themeMode).surface
    )
    .border({
      width: 1,
      color: this.glass
        ? effectiveGlassBorder(paletteForMode(this.themeMode), this.effectMode)
        : paletteForMode(this.themeMode).border
    })
  }
}

@Component
export struct CohavoraHeroCard {
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'off';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @Prop glass: boolean = true;
  private effectInput: EffectInput = new EffectInput();

  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @BuilderParam content: () => void = emptyCardSlot;
  @Prop cardPadding: number = 18;
  @Prop cardRadius: number = 22;
  @Prop cardTag: string = '';

  build() {
    Stack() {
      if (!this.glass) {
        EffectBackground({ scene: EffectScene.HERO, input: this.effectInput })
      }
      Column() {
        this.content()
      }
      .width('100%')
      .padding(this.cardPadding)
    }
    .id(this.cardTag.length > 0 ? this.cardTag : undefined)
    .width('100%')
    .height(LayoutPolicy.wrapContent)
    .borderRadius(this.cardRadius)
    .backgroundColor(
      this.glass
        ? scheduleGlass(paletteForMode(this.themeMode), this.effectMode, this.panelOpacityDelta)
        : paletteForMode(this.themeMode).surfaceTonal
    )
    .clip(true)
    .onTouch((event: TouchEvent) => this.effectInput.handle(event))
    .border({
      width: 1,
      color: this.glass
        ? effectiveGlassBorder(paletteForMode(this.themeMode), this.effectMode)
        : paletteForMode(this.themeMode).accentSoft
    })
  }
}

@Component
export struct CohavoraPrimaryButton {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Prop label: string = '';
  @Prop enabledState: boolean = true;
  @Prop loading: boolean = false;
  @Prop danger: boolean = false;
  @Prop btnTag: string = '';
  @Prop btnHeight: number = 48;
  @Prop accessibilityLabel: string = '';
  @Prop showSymbol: boolean = false;
  @Prop symbolRes: Resource = $r('sys.symbol.video_fill');
  onAction: () => void = () => {};

  build() {
    Button() {
      Row({ space: 6 }) {
        if (this.loading) {
          LoadingProgress()
            .width(18)
            .height(18)
            .color(paletteForMode(this.themeMode).onAccent)
            .accessibilityLevel('no')
        } else if (this.showSymbol) {
          SymbolGlyph(this.symbolRes)
            .fontSize(16)
            .fontColor([paletteForMode(this.themeMode).onAccent])
            .accessibilityLevel('no')
        }
        Text(this.label)
          .fontSize(15)
          .fontWeight(600)
          .fontColor(paletteForMode(this.themeMode).onAccent)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
      }
      .justifyContent(FlexAlign.Center)
      .alignItems(VerticalAlign.Center)
    }
    .id(this.btnTag.length > 0 ? this.btnTag : undefined)
    .width('100%')
    .height(this.btnHeight)
    .borderRadius(14)
    .enabled(this.enabledState && !this.loading)
    .opacity(this.enabledState ? 1.0 : 0.5)
    .backgroundColor(
      this.danger
        ? paletteForMode(this.themeMode).danger
        : paletteForMode(this.themeMode).accent
    )
    .accessibilityText(this.accessibilityLabel.length > 0 ? this.accessibilityLabel : this.label)
    .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
    .onClick(() => {
      if (this.enabledState && !this.loading) {
        this.onAction();
      }
    })
  }
}

@Component
export struct CohavoraOutlineButton {
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'off';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Prop label: string = '';
  @Prop enabledState: boolean = true;
  @Prop danger: boolean = false;
  @Prop btnTag: string = '';
  @Prop btnHeight: number = 46;
  @Prop fullWidth: boolean = true;
  @Prop horizontalPadding: number = 14;
  @Prop accessibilityLabel: string = '';
  @Prop showSymbol: boolean = false;
  @Prop symbolRes: Resource = $r('sys.symbol.plus');
  onAction: () => void = () => {};

  build() {
    Button() {
      Row({ space: 6 }) {
        if (this.showSymbol) {
          SymbolGlyph(this.symbolRes)
            .fontSize(16)
            .fontColor([
              this.danger
                ? paletteForMode(this.themeMode).danger
                : paletteForMode(this.themeMode).text
            ])
            .accessibilityLevel('no')
        }
        Text(this.label)
          .fontSize(14)
          .fontWeight(FontWeight.Medium)
          .fontColor(
            this.danger
              ? paletteForMode(this.themeMode).danger
              : paletteForMode(this.themeMode).text
          )
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
      }
      .justifyContent(FlexAlign.Center)
      .alignItems(VerticalAlign.Center)
    }
    .id(this.btnTag.length > 0 ? this.btnTag : undefined)
    .width(this.fullWidth ? '100%' : LayoutPolicy.wrapContent)
    .height(this.btnHeight)
    .padding({ left: this.horizontalPadding, right: this.horizontalPadding })
    .borderRadius(14)
    .enabled(this.enabledState)
    .opacity(this.enabledState ? 1.0 : 0.5)
    .backgroundColor(cardGlass(paletteForMode(this.themeMode), this.effectMode, this.panelOpacityDelta))
    .border({
      width: 1,
      color: this.danger
        ? paletteForMode(this.themeMode).danger
        : effectiveGlassBorder(paletteForMode(this.themeMode), this.effectMode)
    })
    .accessibilityText(this.accessibilityLabel.length > 0 ? this.accessibilityLabel : this.label)
    .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
    .onClick(() => {
      if (this.enabledState) {
        this.onAction();
      }
    })
  }
}

@Component
export struct StatusBadgePill {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Prop text: string = '';
  @Prop tone: StatusBadgeTone = StatusBadgeTone.NEUTRAL;
  @Prop pillTag: string = '';
  @Prop accessibilityLabel: string = '';
  @Prop showDot: boolean = false;
  @Prop showSymbol: boolean = false;
  @Prop symbolRes: Resource = $r('sys.symbol.lock_fill');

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

@Component
export struct AvatarCircle {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Prop displayName: string = '';
  @Prop imageUrl: string = '';
  @Prop sizeVp: number = 42;
  @Prop highlighted: boolean = false;
  @Prop presenceStatus: UserPresenceStatus | string = '';
  @Prop fillColor: string = '';
  @Prop accessibilityLabel: string = '';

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

      Circle({
        width: Math.max(10, Math.round(this.sizeVp * 0.27)),
        height: Math.max(10, Math.round(this.sizeVp * 0.27))
      })
        .fill(this.resolvedDotColor().length > 0 ? this.resolvedDotColor() : '#00000000')
        .stroke(paletteForMode(this.themeMode).surface)
        .strokeWidth(1.5)
        .visibility(this.resolvedDotColor().length > 0 ? Visibility.Visible : Visibility.None)
        .accessibilityLevel('no')
    }
    .width(this.sizeVp)
    .height(this.sizeVp)
    .accessibilityText(this.resolvedAccessibilityText())
  }
}

@Component
export struct CohavoraSwitchRow {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Prop title: string = '';
  @Prop subtitle: string = '';
  @Prop isOn: boolean = false;
  @Prop enabledState: boolean = true;
  @Prop switchTag: string = '';
  @Prop accessibilityLabel: string = '';
  onToggle: (nextValue: boolean) => void = (_v: boolean) => {};

  build() {
    Row({ space: 12 }) {
      Column({ space: 2 }) {
        Text(this.title)
          .fontSize(15)
          .fontWeight(FontWeight.Medium)
          .fontColor(paletteForMode(this.themeMode).text)
        if (this.subtitle.length > 0) {
          Text(this.subtitle)
            .fontSize(12)
            .fontColor(paletteForMode(this.themeMode).textMuted)
        }
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)

      Toggle({ type: ToggleType.Switch, isOn: this.isOn })
        .id(this.switchTag.length > 0 ? this.switchTag : undefined)
        .enabled(this.enabledState)
        .opacity(this.enabledState ? 1.0 : 0.55)
        .selectedColor(paletteForMode(this.themeMode).accent)
        .accessibilityText(this.accessibilityLabel.length > 0 ? this.accessibilityLabel : this.title)
        .onChange((value: boolean) => {
          if (this.enabledState) {
            this.onToggle(value);
          }
        })
    }
    .width('100%')
    .padding({ top: 8, bottom: 8 })
  }
}

@Component
struct FloatingNavTabPill {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;

  @Prop tabId: string = 'home';
  @Prop active: boolean = false;
  @Prop fallbackActiveBg: boolean = false;
  @Prop label: string = '';
  @Prop tag: string = '';
  @Prop badgeCount: number = 0;
  @Prop accessibilityLabel: string = '';
  onTap: () => void = () => {};

  private resolvedAccessibilityText(): string {
    if (this.accessibilityLabel.length > 0) {
      return this.accessibilityLabel;
    }
    if (this.label.length > 0) {
      return this.label;
    }
    return AppStrings.get('a11y_nav_rail_tab');
  }

  private resolveTabSymbol(): Resource {
    if (this.tabId === 'contacts') {
      return $r('sys.symbol.person_2_fill');
    }
    if (this.tabId === 'meeting') {
      return $r('sys.symbol.video_fill');
    }
    if (this.tabId === 'settings') {
      return $r('sys.symbol.gearshape_fill');
    }
    return $r('sys.symbol.calendar');
  }

  build() {
    Column({ space: 2 }) {
      Stack({ alignContent: Alignment.TopEnd }) {
        Stack({ alignContent: Alignment.Center }) {
          SymbolGlyph(this.resolveTabSymbol())
            .fontSize(19)
            .fontColor([
              this.active
                ? paletteForMode(this.themeMode).accent
                : paletteForMode(this.themeMode).textMuted
            ])
            .accessibilityLevel('no')
        }
        .width(48)
        .height(28)
        .borderRadius(999)
        .backgroundColor(this.fallbackActiveBg ? paletteForMode(this.themeMode).accentSoft : Color.Transparent)

        if (this.tabId === 'meeting') {
          Circle({ width: 6, height: 6 })
            .fill(paletteForMode(this.themeMode).success)
            .margin({ top: 4, right: 8 })
            .accessibilityLevel('no')
        } else if (this.badgeCount === -1) {
          Circle({ width: 7, height: 7 })
            .fill(paletteForMode(this.themeMode).warning)
            .margin({ top: 3, right: 7 })
            .accessibilityLevel('no')
        } else if (this.badgeCount > 0) {
          Text(this.badgeCount > 99 ? '99+' : this.badgeCount.toString())
            .fontSize(8.5)
            .fontWeight(FontWeight.Bold)
            .fontColor('#FFFFFFFF')
            .padding({ left: 4, right: 4, top: 1, bottom: 1 })
            .borderRadius(999)
            .backgroundColor(paletteForMode(this.themeMode).danger)
            .margin({ top: 1, right: 4 })
        }
      }
      .width(48)
      .height(28)

      Text(this.label)
        .fontSize(10.5)
        .fontWeight(this.active ? FontWeight.Bold : FontWeight.Medium)
        .fontColor(
          this.active
            ? paletteForMode(this.themeMode).accent
            : paletteForMode(this.themeMode).textMuted
        )
        .maxLines(1)
        .textOverflow({ overflow: TextOverflow.Ellipsis })
    }
    .id(this.tag)
    .width('100%')
    .height(50)
    .padding({ top: 4, bottom: 4 })
    .justifyContent(FlexAlign.Center)
    .alignItems(HorizontalAlign.Center)
    .borderRadius(999)
    .accessibilityText(this.resolvedAccessibilityText())
    .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
    .onClick(() => {
      this.onTap();
    })
  }
}

/**
 * Centered floating glass navigation capsule constrained to max 460vp and honoring
 * the window's bottom avoid area inset.
 */
@Component
export struct FloatingGlassNavBar {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'off';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(COHAVORA_BOTTOM_INSET_VP_KEY) bottomAvoidInsetVp: number = 0;

  @Prop activeTabId: string = 'home';
  @Prop inMeeting: boolean = false;
  @Prop showContactsTab: boolean = true;
  @Prop homeLabel: string = 'Meetings';
  @Prop contactsLabel: string = 'Contacts';
  @Prop meetingLabel: string = 'In Meeting';
  @Prop settingsLabel: string = 'Settings';
  @Prop homeAccessibilityLabel: string = '';
  @Prop contactsAccessibilityLabel: string = '';
  @Prop meetingAccessibilityLabel: string = '';
  @Prop settingsAccessibilityLabel: string = '';
  @Prop contactsBadgeCount: number = 0;
  @Prop settingsPendingRestart: boolean = false;
  @State private trackWidthVp: number = 0;
  onSelectTab: (tabId: string) => void = (_tabId: string) => {};

  private tabCount(): number {
    let count: number = 2; // home + settings
    if (this.showContactsTab) {
      count += 1;
    }
    if (this.inMeeting) {
      count += 1;
    }
    return count;
  }

  private resolveActiveIndex(): number {
    if (this.activeTabId === 'contacts' && this.showContactsTab) {
      return 1;
    }
    if (this.activeTabId === 'meeting' && this.inMeeting) {
      return this.showContactsTab ? 2 : 1;
    }
    if (this.activeTabId === 'settings') {
      return this.tabCount() - 1;
    }
    return 0;
  }

  private pillOffsetXVp(): number {
    const slotW: number = this.trackWidthVp / this.tabCount();
    return Math.max(0, (this.resolveActiveIndex() + 0.5) * slotW - 24);
  }

  build() {
    Row() {
      Column() {
        Stack({ alignContent: Alignment.TopStart }) {
          if (this.trackWidthVp > 0) {
            Column()
              .width(48)
              .height(28)
              .borderRadius(999)
              .backgroundColor(paletteForMode(this.themeMode).accentSoft)
              .translate({ x: this.pillOffsetXVp(), y: 4 })
              .animation({ duration: 200, curve: Curve.FastOutSlowIn })
              .zIndex(0)
              .hitTestBehavior(HitTestMode.None)
          }

          Row() {
            FloatingNavTabPill({
              tabId: 'home',
              active: this.activeTabId === 'home',
              fallbackActiveBg: this.trackWidthVp <= 0 && this.activeTabId === 'home',
              label: this.homeLabel,
              tag: CohavoraTestTags.NAV_TAB_HOME,
              badgeCount: 0,
              accessibilityLabel: this.homeAccessibilityLabel.length > 0
                ? this.homeAccessibilityLabel
                : AppStrings.get('a11y_nav_home'),
              onTap: () => {
                this.onSelectTab('home');
              }
            })
            .layoutWeight(1)

            if (this.showContactsTab) {
              FloatingNavTabPill({
                tabId: 'contacts',
                active: this.activeTabId === 'contacts',
                fallbackActiveBg: this.trackWidthVp <= 0 && this.activeTabId === 'contacts',
                label: this.contactsLabel,
                tag: CohavoraTestTags.NAV_TAB_CONTACTS,
                badgeCount: this.contactsBadgeCount,
                accessibilityLabel: this.contactsAccessibilityLabel.length > 0
                  ? this.contactsAccessibilityLabel
                  : AppStrings.get('a11y_nav_contacts'),
                onTap: () => {
                  this.onSelectTab('contacts');
                }
              })
              .layoutWeight(1)
            }

            if (this.inMeeting) {
              FloatingNavTabPill({
                tabId: 'meeting',
                active: this.activeTabId === 'meeting',
                fallbackActiveBg: this.trackWidthVp <= 0 && this.activeTabId === 'meeting',
                label: this.meetingLabel,
                tag: CohavoraTestTags.NAV_TAB_MEETING,
                badgeCount: 0,
                accessibilityLabel: this.meetingAccessibilityLabel.length > 0
                  ? this.meetingAccessibilityLabel
                  : AppStrings.get('a11y_nav_meetings'),
                onTap: () => {
                  this.onSelectTab('meeting');
                }
              })
              .layoutWeight(1)
            }

            FloatingNavTabPill({
              tabId: 'settings',
              active: this.activeTabId === 'settings',
              fallbackActiveBg: this.trackWidthVp <= 0 && this.activeTabId === 'settings',
              label: this.settingsLabel,
              tag: CohavoraTestTags.NAV_TAB_SETTINGS,
              badgeCount: this.settingsPendingRestart ? -1 : 0,
              accessibilityLabel: this.settingsAccessibilityLabel.length > 0
                ? this.settingsAccessibilityLabel
                : AppStrings.get('a11y_nav_settings'),
              onTap: () => {
                this.onSelectTab('settings');
              }
            })
            .layoutWeight(1)
          }
          .width('100%')
          .height(50)
          .zIndex(1)
        }
        .width('100%')
        .height(50)
        .onAreaChange((_oldArea: Area, newArea: Area) => {
          const w: number = Number(newArea.width);
          if (w > 0 && Math.abs(w - this.trackWidthVp) > 0.5) {
            this.trackWidthVp = w;
          }
        })
      }
      .id(CohavoraTestTags.NAV_BAR)
      .width('100%')
      .constraintSize({ maxWidth: 460 })
      .padding({ left: 8, right: 8, top: 6, bottom: 6 })
      .borderRadius(999)
      .backgroundColor(navGlassBg(paletteForMode(this.themeMode), this.effectMode, this.panelOpacityDelta))
      .border({
        width: 1,
        color: paletteForMode(this.themeMode).glassBorder
      })
      .shadow({
        radius: 16,
        color: paletteForMode(this.themeMode).isDark ? '#40000000' : '#1E000000',
        offsetX: 0,
        offsetY: 6
      })
    }
    .width('100%')
    .justifyContent(FlexAlign.Center)
    .padding({
      left: 16,
      right: 16,
      top: 6,
      bottom: Math.max(12, this.bottomAvoidInsetVp + 8)
    })
  }
}
